// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/ocr/jobs.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "internal/transport/poll.hpp"
#include "runtime/memory_pressure.hpp"
#include "runtime/worker_server.hpp"
#include "sys/sys.hpp"

#include "support/export_document.hpp"
#include "support/genpdf.hpp"
#include "support/qt_ipc.hpp"
#include <QGuiApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace paperbox::worker::engine;
using namespace paperbox::worker::sys;
using ::paperbox::internal::ipc::IoResult;
using ::paperbox::internal::ipc::MonotonicDeadline;
using ::paperbox::internal::ipc::PollLoop;
using ::paperbox::internal::ipc::waitForFd;

namespace {

::paperbox::model::OcrResult completeOcrWithoutRecognition(
    int fd, const std::string&, int, const std::string&, float, CancellationCookie*, const std::string&)
{
    FileDescriptor input(fd);
    return { ::paperbox::model::OcrStatus::Success, { } };
}

} // namespace

namespace paperbox::worker::runtime {

class TestWorkerNativeRuntime : public QObject {
    Q_OBJECT

private slots:

    void operationBudgetScope()
    {
        using namespace ::paperbox::internal::protocol;
        using ::paperbox::model::SetLayerRequest;

        struct Case {
            const char* name;
            RequestPayload payload;
            bool expected;
        };

        const Case cases[] {
            { "ping", PingRequest { std::string { } }, false },
            { "release-frame-slot", ReleaseFrameSlotRequest { 1, 1 }, false },
            { "ocr-result", OcrResultRequest { 1 }, false },
            { "cancel-ocr", CancelOcrJobsRequest { }, false },
            { "output-formats", OutputFormatsRequest { }, false },
            { "sign-reply", SignReply { }, false },
            { "ocr-page", OcrPageRequest { }, false },
            { "export-async", ExportRequest { { }, { }, { }, true }, false },
            { "open", OpenRequest { }, true },
            { "close", CloseRequest { }, true },
            { "render", RenderRequest { }, true },
            { "text-boxes", TextBoxesRequest { }, true },
            { "metadata", MetadataRequest { }, true },
            { "synopsis", SynopsisRequest { }, true },
            { "fonts", FontsRequest { }, true },
            { "embedded-files", EmbeddedFilesRequest { }, true },
            { "annotation-add", AnnotationAddRequest { }, true },
            { "annotation-modify", AnnotationModifyRequest { }, true },
            { "annotation-remove", AnnotationRemoveRequest { }, true },
            { "form-update", FormUpdateRequest { }, true },
            { "form-reset", FormResetRequest { }, true },
            { "form-button-click", FormButtonClickRequest { }, true },
            { "layers", LayersRequest { }, true },
            { "set-layer", SetLayerRequest { }, true },
            { "resolve-link", ResolveLinkRequest { }, true },
            { "settings", SettingsRequest { }, true },
            { "export-sync", ExportRequest { }, true },
            { "sign", SignRequest { }, true },
        };
        for (const auto& row : cases) {
            if (::paperbox::worker::runtime::requiresOperationBudget(row.payload) != row.expected)
                QFAIL(row.name);
        }
    }

    void oversizedResponse_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("normal-render") << 0;
        QTest::newRow("oversized-optional-links") << 1;
        QTest::newRow("oversized-required-payload") << 2;
    }

    void oversizedResponse()
    {
        REQUIRE_IPC();
        int sockets[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        WorkerServer server({ }, nullptr, { }, -1, { });
        server.m_client = std::make_unique<::paperbox::internal::ipc::CtrlChannel>(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        ::paperbox::internal::protocol::RenderResponse rendered {
            { 13, 2, 5, 100, 100, 400, ::paperbox::internal::protocol::PixelFormatRgba8888 }, std::nullopt
        };
        ::paperbox::internal::protocol::ResponseMessage response { 7, rendered, std::nullopt };
        QFETCH(int, kind);
        if (kind == 1) {
            auto& metadata = std::get<::paperbox::internal::protocol::RenderResponse>(response.payload).links.emplace();
            metadata.generation = 9;
            metadata.links.emplace_back().target.uri.assign(
                ::paperbox::internal::protocol::limit::MaxControlMessageBytes, 'x');
        } else if (kind == 2) {
            auto& files = response.payload.emplace<::paperbox::internal::protocol::EmbeddedFilesResponse>().files;
            files.emplace_back().data.resize(::paperbox::internal::protocol::limit::MaxControlMessageBytes);
        }
        std::string error;
        QVERIFY2(server.writeResponse(response, &error), error.c_str());
        QVERIFY(error.empty());
        ::paperbox::internal::protocol::ResponseMessage received;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::readMessage(peer, &received, 1000, &error), error.c_str());
        QCOMPARE(received.id, response.id);
        if (kind == 2) {
            QVERIFY(received.error);
            QCOMPARE(received.error->code, ::paperbox::model::ErrorCode::ResourceLimit);
            return;
        }
        QVERIFY(!received.error);
        const auto& image = std::get<::paperbox::internal::protocol::RenderResponse>(received.payload);
        QCOMPARE(image.frame.transferId, rendered.frame.transferId);
        QCOMPARE(image.frame.slotId, rendered.frame.slotId);
        QCOMPARE(image.frame.leaseId, rendered.frame.leaseId);
        QCOMPARE(image.links.has_value(), kind == 1);
        if (image.links) {
            QCOMPARE(image.links->generation, 9u);
            QVERIFY(image.links->links.empty());
            QVERIFY(image.links->error.starts_with("resource limit:"));
        }
    }

    void workerServerRejectsMalformedDeferredFrame()
    {
        WorkerServer server({ }, nullptr, { }, -1, { });
        std::string error;
        QVERIFY(!server.processFrame(&error, std::vector<std::byte> { std::byte { 0x7f } }));
        QVERIFY(!error.empty());
    }

    void workerServerRunFailsWithoutListener()
    {
        WorkerServer server({ }, nullptr, { }, -1, { });
        std::string error;
        QCOMPARE(server.run(&error), 1);
        QVERIFY(!error.empty());
    }

    void workerServerRunRejectsMalformedDeferredFrame()
    {
        REQUIRE_IPC();
        int sockets[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        WorkerServer server({ }, nullptr, { }, -1, { });
        server.m_client = std::make_unique<::paperbox::internal::ipc::CtrlChannel>(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        server.m_commandService = std::make_unique<CommandService>(SessionContext { });
        QVERIFY(server.m_commandService->deferIncoming(std::vector<std::byte> { std::byte { 0x7f } }));
        std::string error;
        QCOMPARE(server.run(&error), 0);
        QVERIFY(!server.m_client);
        QVERIFY(!server.m_commandService);
    }

    void workerServerRunServesPingAndExitsOnDisconnect()
    {
        REQUIRE_IPC();
        using namespace ::paperbox::internal::protocol;
        int sockets[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        WorkerServer server({ }, nullptr, { }, -1, { });
        server.m_client = std::make_unique<::paperbox::internal::ipc::CtrlChannel>(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        server.m_commandService = std::make_unique<CommandService>(
            SessionContext { .sandbox = { }, .fdChannel = nullptr, .controlChannel = server.m_client.get() });

        std::string runError;
        int result = -1;
        std::jthread runner([&] { result = server.run(&runError); });
        std::string error;
        const RequestMessage request { 7, PingRequest { std::string(::paperbox::internal::ipc::COMPAT) } };
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::writeMessage(peer, request, 1000, &error), error.c_str());
        ResponseMessage response;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::readMessage(peer, &response, 1000, &error), error.c_str());
        QCOMPARE(response.id, request.id);
        QVERIFY(!response.error);
        QVERIFY(std::holds_alternative<PingResponse>(response.payload));
        peer.close();
        runner.join();
        QCOMPARE(result, 0);
        QVERIFY(runError.empty());
    }

    void workerServerReportsFrameWriteFailure()
    {
        REQUIRE_IPC();
        using namespace ::paperbox::internal::protocol;
        int sockets[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        WorkerServer server({ }, nullptr, { }, -1, { });
        server.m_client = std::make_unique<::paperbox::internal::ipc::CtrlChannel>(sockets[0]);
        server.m_commandService = std::make_unique<CommandService>(
            SessionContext { .sandbox = { }, .fdChannel = nullptr, .controlChannel = server.m_client.get() });
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        std::string error;
        const RequestMessage request { 8, PingRequest { std::string(::paperbox::internal::ipc::COMPAT) } };
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::writeMessage(peer, request, 1000, &error), error.c_str());
        peer.close();
        error.clear();
        QVERIFY(!server.processFrame(&error));
        QVERIFY(!error.empty());
    }

    void workerServerWritesNotificationsAndPageLinks()
    {
        REQUIRE_IPC();
        using namespace ::paperbox::internal::protocol;
        int sockets[2];
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        WorkerServer server({ }, nullptr, { }, -1, { });
        server.m_client = std::make_unique<::paperbox::internal::ipc::CtrlChannel>(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        server.m_commandService = std::make_unique<CommandService>(
            SessionContext { .sandbox = { }, .fdChannel = nullptr, .controlChannel = server.m_client.get() });
        std::string error;
        QVERIFY(server.writeOcrNotifications(&error));
        QVERIFY(server.writeExportNotifications(&error));

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("links.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        const auto opened =
            server.m_commandService->openFdResponse(1, ::dup(source.handle()), QFile::encodeName(path).toStdString());
        QVERIFY2(!opened.error, opened.error ? opened.error->message.c_str() : "");
        QVERIFY(server.m_commandService->hasPendingPageLinks());
        const auto generation = std::get<OpenResponse>(opened.payload).linkGeneration;
        QVERIFY2(server.writePageLinks(&error), error.c_str());
        NotificationMessage notification;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::readMessage(peer, &notification, 1000, &error), error.c_str());
        const auto* links = std::get_if<PageLinksNotification>(&notification.payload);
        QVERIFY(links);
        QCOMPARE(links->generation, generation);
        QCOMPARE(links->pages.size(), std::size_t(1));
        QVERIFY(!server.m_commandService->hasPendingPageLinks());

        const auto reopened =
            server.m_commandService->openFdResponse(2, ::dup(source.handle()), QFile::encodeName(path).toStdString());
        QVERIFY2(!reopened.error, reopened.error ? reopened.error->message.c_str() : "");
        peer.close();
        error.clear();
        QVERIFY(!server.writePageLinks(&error));
        QVERIFY(!error.empty());
    }

    void eventFdDispatchesPollCallbacks()
    {
        std::string error;
        auto event = createEventFd(&error);
        QVERIFY(event && error.empty());
        eventfd_t signal = 1;
        QVERIFY(::eventfd_write(event->get(), signal) == 0);
        MonotonicDeadline deadline(std::chrono::milliseconds(100));
        QVERIFY(waitForFd(event->get(), POLLIN, deadline, &error) == IoResult::Complete);
        eventfd_t consumed = 0;
        QVERIFY(::eventfd_read(event->get(), &consumed) == 0 && consumed == 1);

        // Infinite deadline verification
        QVERIFY(MonotonicDeadline::never().pollTimeoutMilliseconds() == -1);
        QVERIFY(MonotonicDeadline().pollTimeoutMilliseconds() == -1);

        PollLoop loop;
        bool dispatched = false;
        QVERIFY(loop.watch(event->get(), POLLIN, [&](short events) {
            QVERIFY(events & POLLIN);
            eventfd_t value = 0;
            QVERIFY(::eventfd_read(event->get(), &value) == 0);
            dispatched = value == 2;
        }));
        signal = 2;
        QVERIFY(::eventfd_write(event->get(), signal) == 0);
        MonotonicDeadline loopDeadline(std::chrono::milliseconds(100));
        QVERIFY(loop.runOnce(loopDeadline, &error) == 1 && dispatched);
        loop.unwatch(event->get());
    }

    void pollCallbackSurvivesWatchMutation_data()
    {
        QTest::addColumn<bool>("replaceWatch");
        QTest::newRow("remove") << false;
        QTest::newRow("replace") << true;
    }

    void pollCallbackSurvivesWatchMutation()
    {
        QFETCH(bool, replaceWatch);
        auto event = createEventFd();
        QVERIFY(event);
        QVERIFY(::eventfd_write(event->get(), 1) == 0);

        PollLoop loop;
        auto state = std::make_shared<int>(42);
        std::weak_ptr<int> lifetime = state;
        bool aliveDuringCallback = false;
        bool replacementCalled = false;
        QVERIFY(loop.watch(event->get(), POLLIN, [&, state](short) {
            // Copy everything needed after mutation to the stack so the
            // regression check itself does not access a destroyed closure.
            auto* lifetimePtr = &lifetime;
            auto* alivePtr = &aliveDuringCallback;
            if (replaceWatch) {
                loop.watch(event->get(), POLLIN, [&](short) { replacementCalled = true; });
            } else {
                loop.unwatch(event->get());
            }
            *alivePtr = !lifetimePtr->expired();
        }));
        state.reset();
        auto deadline = MonotonicDeadline::fromMilliseconds(100);
        QCOMPARE(loop.runOnce(deadline), 1);
        QVERIFY(aliveDuringCallback);
        QVERIFY(lifetime.expired());
        QVERIFY(!replacementCalled);

        deadline = MonotonicDeadline::fromMilliseconds(0);
        QCOMPARE(loop.runOnce(deadline), replaceWatch ? 1 : 0);
        QCOMPARE(replacementCalled, replaceWatch);
    }

    void memfdSealsPreventResizing()
    {
        std::string error;
        auto memfd = createMemfd("paperbox-worker-test", 4096, &error);
        QVERIFY(memfd && error.empty());
        const int seals = ::fcntl(memfd->get(), F_GET_SEALS);
        QVERIFY(seals >= 0 && (seals & (F_SEAL_SHRINK | F_SEAL_GROW)) == (F_SEAL_SHRINK | F_SEAL_GROW));
        errno = 0;
        QVERIFY(::ftruncate(memfd->get(), 2048) != 0 && errno == EPERM);
        errno = 0;
        QVERIFY(::ftruncate(memfd->get(), 8192) != 0 && errno == EPERM);
        void* mapped = ::mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, memfd->get(), 0);
        QVERIFY(mapped != MAP_FAILED);
        Mapping mapping(mapped, 4096);
        std::memcpy(mapping.data(), "ok", 3);
        QVERIFY(std::strcmp(static_cast<const char*>(mapping.data()), "ok") == 0);
    }

    void cancelledJobsRetainExecutionCapacity_data()
    {
        QTest::addColumn<int>("limit");
        QTest::newRow("single-runner") << 1;
        QTest::newRow("multiple-runners") << 3;
    }

    void cancelledJobsRetainExecutionCapacity()
    {
        REQUIRE_IPC();
        QFETCH(int, limit);
        const auto runner =
            +[](int fd, const std::string&, int, const std::string&, float, CancellationCookie*, const std::string&)
            -> ::paperbox::model::OcrResult {
            FileDescriptor input(fd);
            // Signal entry and wait at a barrier even after cancellation. Closing
            // the test endpoint also releases the runner if an assertion fails.
            const char entered = 'x';
            if (::send(fd, &entered, 1, MSG_NOSIGNAL) == 1) {
                char release;
                while (::read(fd, &release, 1) < 0 && errno == EINTR) { }
            }
            return { ::paperbox::model::OcrStatus::Success, { { "stale", 0, 0, 1, 1, true } } };
        };
        OcrJobs jobs(static_cast<std::size_t>(limit), runner, 100);
        int sockets[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0);
        FileDescriptor input(sockets[0]);
        FileDescriptor barrier(sockets[1]);
        for (int index = 0; index < limit; ++index) {
            const int fd = ::dup(input.get());
            QVERIFY(fd >= 0);
            QVERIFY(jobs.submit(fd, { }, 0, "eng", 225.0f));
            auto deadline = MonotonicDeadline::fromMilliseconds(3000);
            QCOMPARE(waitForFd(barrier.get(), POLLIN, deadline), IoResult::Complete);
            char entered;
            QCOMPARE(::read(barrier.get(), &entered, 1), ssize_t(1));
        }

        const auto submitReplacement = [&] {
            return jobs.submit(::open("/dev/null", O_RDONLY | O_CLOEXEC), { }, 0, "eng", 225.0f);
        };
        for (int attempt = 0; attempt < 3; ++attempt) {
            jobs.cancelAll();
            QVERIFY(jobs.drainNotifications().empty());
            QVERIFY(!submitReplacement());
        }

        // Closing the barrier releases all runners, making capacity reusable.
        barrier.reset();
        std::optional<std::uint64_t> replacement;
        QTRY_VERIFY_WITH_TIMEOUT(replacement || (replacement = submitReplacement()), 3000);
        auto deadline = MonotonicDeadline::fromMilliseconds(3000);
        QCOMPARE(waitForFd(jobs.eventFd(), POLLIN, deadline), IoResult::Complete);
        const auto notifications = jobs.drainNotifications();
        QCOMPARE(notifications.size(), std::size_t(1));
        QCOMPARE(notifications.front().jobId, *replacement);
        QVERIFY(jobs.take(*replacement));
    }

    void completedResultsHaveOneConsumer()
    {
        std::string error;
        // Completed results are retained until their single consumer takes them.
        OcrJobs completedJobs(1, completeOcrWithoutRecognition, 10);
        const int completedInput = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        QVERIFY(completedInput >= 0);
        const auto completedJob = completedJobs.submit(completedInput, { }, 0, "eng", 225.0f);
        QVERIFY(completedJob.has_value());
        auto completionDeadline = MonotonicDeadline::fromMilliseconds(3000);
        QVERIFY(waitForFd(completedJobs.eventFd(), POLLIN, completionDeadline, &error) == IoResult::Complete);
        const auto notifications = completedJobs.drainNotifications();
        QCOMPARE(notifications.size(), std::size_t(1));
        QCOMPARE(notifications.front().jobId, *completedJob);
        const auto result = completedJobs.take(*completedJob);
        QVERIFY(result);
        QCOMPARE(result->status, ::paperbox::model::OcrStatus::Success);
        QVERIFY(!completedJobs.take(*completedJob).has_value());
    }

    void watchdogCancellationNotifiesAndReleasesCapacity()
    {
        std::string error;
        // A watchdog-cancelled job must notify the host and free capacity after
        // take(), so the next page can run. No PDF or Tesseract is needed.
        const auto runner = +[](int fd,
                                const std::string&,
                                int page,
                                const std::string&,
                                float,
                                CancellationCookie* cookie,
                                const std::string& directory) -> ::paperbox::model::OcrResult {
            FileDescriptor inputFd(fd);
            if (directory != "/test/tessdata")
                return { ::paperbox::model::OcrStatus::Failed, { } };
            if (page == 0) {
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (!cookie->isCancelled() && std::chrono::steady_clock::now() < until)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            // Success with partial text deliberately exercises cancellation's
            // override of the runner result.
            return { ::paperbox::model::OcrStatus::Success, { { "text", 0, 0, 1, 1, true } } };
        };
        OcrJobs watchdogJobs(1, runner, 1);
        const ::paperbox::model::OcrStatus expectedStatuses[] = { ::paperbox::model::OcrStatus::Cancelled,
                                                                  ::paperbox::model::OcrStatus::Success };
        for (int page = 0; page < 2; ++page) {
            const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
            QVERIFY(fd >= 0);
            const auto id = watchdogJobs.submit(fd, { }, page, "eng", 225.0f, "/test/tessdata");
            QVERIFY(id);
            auto completionDeadline = MonotonicDeadline::fromMilliseconds(3000);
            QVERIFY(waitForFd(watchdogJobs.eventFd(), POLLIN, completionDeadline, &error) == IoResult::Complete);
            const auto notifications = watchdogJobs.drainNotifications();
            QVERIFY(notifications.size() == 1 && notifications.front().jobId == *id
                    && notifications.front().page == page);
            const auto result = watchdogJobs.take(*id);
            QVERIFY(result && result->status == expectedStatuses[page]);
            QVERIFY(result->boxes.size() == (page == 0 ? 0U : 1U));
            QVERIFY(!watchdogJobs.take(*id));
            QVERIFY(watchdogJobs.drainNotifications().empty());
        }
    }

    void takeAndCancelDoNotDeadlock()
    {
        // take() and cancelAll() must use the same lock order. Run them together
        // repeatedly so a future change cannot reintroduce the lock inversion.
        for (int iteration = 0; iteration < 256; ++iteration) {
            OcrJobs concurrentJobs(1, completeOcrWithoutRecognition, 10);
            const int inputFd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
            QVERIFY(inputFd >= 0);
            const auto concurrentJob = concurrentJobs.submit(inputFd, { }, 0, "eng", 225.0f);
            QVERIFY(concurrentJob.has_value());

            std::atomic<int> ready { 0 };
            std::atomic_bool start { false };
            std::thread takeThread([&] {
                ready.fetch_add(1, std::memory_order_release);
                while (!start.load(std::memory_order_acquire))
                    std::this_thread::yield();
                (void)concurrentJobs.take(*concurrentJob);
            });
            std::thread cancelThread([&] {
                ready.fetch_add(1, std::memory_order_release);
                while (!start.load(std::memory_order_acquire))
                    std::this_thread::yield();
                concurrentJobs.cancelAll();
            });
            while (ready.load(std::memory_order_acquire) != 2)
                std::this_thread::yield();
            start.store(true, std::memory_order_release);
            takeThread.join();
            cancelThread.join();
            QVERIFY(!concurrentJobs.take(*concurrentJob));
            QVERIFY(concurrentJobs.drainNotifications().empty());
        }
    }

    void destructionClosesCompletionDescriptor()
    {
        // Destruction closes the completion channel even with a submitted job.
        int completionFd = -1;
        {
            OcrJobs jobs(1, completeOcrWithoutRecognition, 10);
            completionFd = jobs.eventFd();
            QVERIFY(completionFd >= 0);
            const int input = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
            QVERIFY(input >= 0);
            QVERIFY(jobs.submit(input, { }, 0, "eng", 225.0f));
        }
        errno = 0;
        QVERIFY(::fcntl(completionFd, F_GETFD) == -1 && errno == EBADF);
    }

    void idleTrimPolicyMatchesThresholds()
    {
        // Idle-trim decision is pure and table-driven: trim only after an idle
        // pause with enough accumulated render pressure, never on the hot path.
        // Thresholds scale with the configured aggressiveness preset.
        struct PressureCase {
            std::int32_t idleTrim;
            std::uint64_t renders;
            std::uint64_t bytes;
            long long idleMs;
            long long sinceTrimMs;
            bool expected;
        };

        constexpr std::uint64_t MiB = 1024ULL * 1024ULL;
        namespace memory_pressure = ::paperbox::worker::runtime::memory_pressure;
        using IdleTrim = ::paperbox::model::IdleTrimLevel;
        const auto balanced = memory_pressure::idleTrimThresholdsForLevel(IdleTrim::Balanced);
        const long long idleGate = balanced.idleMinMs;
        const long long trimGate = balanced.sinceTrimMinMs;
        const PressureCase pressureCases[] = {
            // Balanced preserves the historical behavior.
            { IdleTrim::Balanced, 0, 0, 5000, 5000, false }, // idle but no pressure
            { IdleTrim::Balanced, 20, 0, idleGate, trimGate, true }, // render-count threshold
            { IdleTrim::Balanced, 19, 0, 5000, 5000, false }, // just below render threshold
            { IdleTrim::Balanced, 1, 128 * MiB, idleGate, trimGate, true }, // byte threshold
            { IdleTrim::Balanced, 1, 128 * MiB - 1, idleGate, trimGate, false }, // just below byte threshold
            { IdleTrim::Balanced, 4, 32 * MiB, idleGate, trimGate, true }, // large frames arm early
            { IdleTrim::Balanced, 3, 32 * MiB, 5000, 5000, false }, // large bytes but too few renders
            { IdleTrim::Balanced, 4, 32 * MiB - 1, 5000, 5000, false }, // enough renders but below large bytes
            { IdleTrim::Balanced, 20, 0, idleGate - 1, 5000, false }, // not idle long enough
            { IdleTrim::Balanced, 20, 0, 5000, trimGate - 1, false }, // trimmed too recently
            // Conservative needs roughly twice the pressure and idle time.
            { IdleTrim::Conservative, 20, 0, 5000, 5000, false },
            { IdleTrim::Conservative, 40, 0, 5000, 5000, true },
            { IdleTrim::Conservative, 20, 0, idleGate, 5000, false },
            // Aggressive arms at roughly half the pressure and idle time.
            { IdleTrim::Aggressive, 10, 0, 1000, 1000, true },
            { IdleTrim::Aggressive, 9, 0, 5000, 5000, false },
            { IdleTrim::Aggressive, 1, 64 * MiB, 1000, 1000, true },
            { IdleTrim::Aggressive, 20, 0, idleGate - 1, 5000, true },
            // Unknown levels degrade to Balanced.
            { 99, 20, 0, idleGate, trimGate, true },
            { 99, 19, 0, 5000, 5000, false },
        };
        for (const auto& testCase : pressureCases) {
            const auto idleTrim = memory_pressure::normalizeIdleTrim(testCase.idleTrim);
            if (testCase.idleTrim == 99)
                QVERIFY(idleTrim == IdleTrim::Balanced);
            QVERIFY(memory_pressure::shouldIdleTrim(testCase.renders,
                                                    testCase.bytes,
                                                    testCase.idleMs,
                                                    testCase.sinceTrimMs,
                                                    memory_pressure::idleTrimThresholdsForLevel(idleTrim))
                    == testCase.expected);
        }

        // Off disables trimming; the poll quantum stays a plain keepalive.
        QVERIFY(memory_pressure::normalizeIdleTrim(IdleTrim::Off) == IdleTrim::Off);
        QVERIFY(memory_pressure::idleTrimPollMsForLevel(IdleTrim::Off) == 2000);
        QVERIFY(memory_pressure::idleTrimPollMsForLevel(IdleTrim::Balanced) == idleGate);
        QVERIFY(memory_pressure::idleTrimPollMsForLevel(99) == idleGate);
        // Trim depth: lower store-percentage target evicts more.
        QVERIFY(memory_pressure::idleTrimThresholdsForLevel(IdleTrim::Conservative).storePercent == 75);
        QVERIFY(memory_pressure::idleTrimThresholdsForLevel(IdleTrim::Balanced).storePercent == 50);
        QVERIFY(memory_pressure::idleTrimThresholdsForLevel(IdleTrim::Aggressive).storePercent == 25);
    }
};

} // namespace paperbox::worker::runtime

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    paperbox::worker::runtime::TestWorkerNativeRuntime test;
    return QTest::qExec(&test, argc, argv);
}

#include "native_runtime.moc"
