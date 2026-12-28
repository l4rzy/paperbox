// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            throw std::runtime_error("check failed");                                                                  \
        }                                                                                                              \
    } while (false)
#define CHECK_EQUAL(actual, expected) CHECK((actual) == (expected))

namespace paperbox::host {

template <class T> std::ptrdiff_t count(const std::vector<Event>& events)
{
    return std::count_if(events.begin(), events.end(), [](const Event& e) { return std::holds_alternative<T>(e); });
}

std::size_t countExportCompletions(const std::vector<Event>& events)
{
    return static_cast<std::size_t>(std::count_if(events.begin(), events.end(), [](const Event& event) {
        const auto* progress = std::get_if<signal::ExportProgressEvent>(&event);
        return progress && progress->done();
    }));
}

struct TransportTests {
    static void signingNotifications(int scenario)
    {
        std::vector<Event> events;
        WorkerSession transport([&](Event event) { events.push_back(std::move(event)); });
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        transport.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        transport.m_inFlight = scenario != 7;
        transport.m_signingAuthorization = { 42, "selected" };
        int calls = 0;
        const auto deadline = std::chrono::steady_clock::now()
            + std::chrono::milliseconds(scenario == 8       ? -1
                                            : scenario == 9 ? 20
                                                            : 1000);
        if (scenario != 1) {
            transport.m_signingProvider = [&](const ::paperbox::model::SigningInput&) -> CmsResult {
                ++calls;
                if (scenario == 2)
                    throw std::runtime_error("private credential material");
                if (scenario == 9)
                    std::this_thread::sleep_until(deadline + std::chrono::milliseconds(1));
                return { scenario == 3 ? ::paperbox::model::SigningResult::BadPassphrase
                                       : ::paperbox::model::SigningResult::Success,
                         scenario == 3 ? "rejected" : "",
                         { 1, 2, 3 } };
            };
        }
        const ::paperbox::internal::protocol::SignInput input { scenario == 4 ? 43u : 42u,
                                                                "original-nonce",
                                                                { scenario == 5 ? "other" : "selected", { 1, 2, 3 } } };
        std::string error;
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer, ::paperbox::internal::protocol::NotificationMessage { input }, 1000, &error));
        if (scenario == 6)
            CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
                peer, ::paperbox::internal::protocol::NotificationMessage { input }, 1000, &error));
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::ResponseMessage { 42, ::paperbox::model::SignResponse { }, std::nullopt },
            1000,
            &error));
        const auto response = transport.receiveResponse(42, deadline);
        const bool succeeded = scenario < 4;
        CHECK_EQUAL(response.has_value(), succeeded);
        CHECK_EQUAL(transport.m_ctrl.valid(), succeeded);
        if (succeeded || scenario == 6) {
            std::vector<std::byte> bytes;
            CHECK(::paperbox::internal::ipc::readFrame(peer, &bytes, 1000, &error));
            ::paperbox::internal::protocol::RequestMessage message;
            CHECK(::paperbox::internal::ipc::zpp_codec::decode(bytes, &message, &error));
            const auto* reply = std::get_if<::paperbox::internal::protocol::SignReply>(&message.payload);
            CHECK(reply);
            CHECK_EQUAL(reply->jobId, 42u);
            CHECK_EQUAL(reply->nonce, std::string("original-nonce"));
            CHECK_EQUAL(reply->outcome.result,
                        scenario == 1 || scenario == 2 ? ::paperbox::model::SigningResult::GenericError
                            : scenario == 3            ? ::paperbox::model::SigningResult::BadPassphrase
                                                       : ::paperbox::model::SigningResult::Success);
            CHECK_EQUAL(reply->outcome.cms.empty(), scenario >= 1 && scenario <= 3);
            CHECK(reply->outcome.details.find("private credential material") == std::string::npos);
            CHECK_EQUAL(calls, scenario == 1 ? 0 : 1);
        } else {
            CHECK(calls == 0 || (scenario == 9 && calls == 1));
        }
        if (!succeeded) {
            CHECK(!transport.m_signingProvider);
            CHECK_EQUAL(transport.m_signingAuthorization.requestId, 0u);
        }
    }

    static void receiveResponse(int scenario, bool success)
    {
        std::vector<Event> events;
        WorkerSession transport([&](Event event) { events.push_back(std::move(event)); });
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        transport.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);

        transport.m_inFlight = true;
        transport.m_signingAuthorization = { 42, "selected" };
        transport.m_signingProvider = [](const ::paperbox::model::SigningInput&) {
            return CmsResult { };
        };
        std::string error;
        const auto write = [&](const auto& message) {
            return ::paperbox::internal::ipc::zpp_codec::writeMessage(peer, message, 1000, &error, "test");
        };
        if (scenario == 1) {
            CHECK(write(
                ::paperbox::internal::protocol::NotificationMessage { ::paperbox::signal::OcrDoneEvent { 7, 3 } }));
        }
        if (scenario <= 2) {
            CHECK(write(::paperbox::internal::protocol::ResponseMessage {
                scenario == 2 ? 43u : 42u, std::monostate { }, std::nullopt }));
        } else if (scenario == 3) {
            const std::byte invalid[] { std::byte { 0xff } };
            CHECK(::paperbox::internal::ipc::writeFrame(peer, invalid, 1000, &error));
        } else if (scenario == 4) {
            peer.close();
        } else if (scenario == 6) {
            ::paperbox::internal::protocol::SignInput sign;
            sign.jobId = 99;
            CHECK(write(::paperbox::internal::protocol::NotificationMessage { sign }));
        }
        const auto timeout = std::chrono::milliseconds(scenario == 5 ? -1 : scenario == 7 ? 50 : 1000);
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        const auto response = transport.receiveResponse(42, deadline);
        CHECK_EQUAL(response.has_value(), success);
        CHECK_EQUAL(transport.m_ctrl.valid(), success);
        CHECK_EQUAL(count<signal::OcrDoneEvent>(events), scenario == 1 ? 1 : 0);
        if (success) {
            CHECK_EQUAL(response->id, 42u);
            if (scenario == 1) {
                CHECK_EQUAL(std::get<signal::OcrDoneEvent>(events.front()).jobId, 7u);
                CHECK_EQUAL(std::get<signal::OcrDoneEvent>(events.front()).page, 3);
            }
        } else {
            CHECK(!transport.m_inFlight);
            CHECK_EQUAL(transport.m_signingAuthorization.requestId, 0u);
            CHECK(!transport.m_signingProvider);
        }
    }

    static void publishResponse(int scenario, bool reportFailure, int errors)
    {
        std::vector<Event> events;
        WorkerSession transport([&](Event event) { events.push_back(std::move(event)); });
        CHECK(transport.start(LaunchOptions { WORKER_BUILD_PATH, { }, { } }));
        // Retain the worker's actual channel while a scripted peer supplies the
        // exchange. The process stays alive for call()'s connection check.
        auto workerChannel = std::move(transport.m_ctrl);
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        transport.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);

        ::paperbox::internal::protocol::ResponseMessage expected {
            transport.m_nextId, ::paperbox::internal::protocol::OpenResponse { { }, 123, { } }, std::nullopt
        };
        if (scenario != 0) {
            expected.payload = std::monostate { };
            expected.error =
                ::paperbox::internal::protocol::Error { scenario == 2 ? ::paperbox::model::ErrorCode::Cancelled
                                                                      : ::paperbox::model::ErrorCode::InvalidRequest,
                                                        "open",
                                                        "test failure" };
        }
        std::string error;
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(peer, expected, 1000, &error, "test"));
        // This frame must be drained only after the open response publishes its
        // generation. Otherwise handleNotification() discards it as stale.
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::NotificationMessage {
                ::paperbox::internal::protocol::PageLinksNotification { 123, { }, false, { } } },
            1000,
            &error,
            "test"));
        transport.m_signingProvider = [](const ::paperbox::model::SigningInput&) {
            return CmsResult { };
        };
        const auto epoch = transport.documentEpoch();

        const auto response = transport.call(::paperbox::internal::protocol::OpenRequest { }, reportFailure);
        CHECK(response);
        CHECK_EQUAL(transport.documentEpoch(), epoch + 1);
        CHECK_EQUAL(count<signal::OperationFailedEvent>(events), errors);
        CHECK_EQUAL(count<signal::PageLinksReadyEvent>(events), scenario == 0 ? 1 : 0);
        CHECK_EQUAL(transport.m_linkGeneration, scenario == 0 ? 123u : 0u);
        CHECK(!transport.m_inFlight);
        CHECK(!transport.m_signingProvider);
        CHECK_EQUAL(transport.m_signingAuthorization.requestId, 0u);
    }

    static void exportProgress()
    {
        char pattern[] = "/tmp/paperbox-progress-XXXXXX";
        CHECK(::mkdtemp(pattern));

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup() { std::filesystem::remove_all(path); }
        } cleanup { pattern };

        struct Case {
            std::uint64_t job;
            int completed, total;
            bool finalizing, accepted;
        };

        const Case cases[] { { 42, 2, 10, false, true },   { 42, 10, 10, true, true },  { 41, 2, 10, false, false },
                             { 42, -1, 10, false, false }, { 42, 0, 0, true, false },   { 42, 11, 10, false, false },
                             { 42, 2, 10, true, false },   { 42, 10, 10, false, false } };
        for (const auto& row : cases) {
            std::vector<Event> events;
            WorkerSession transport([&](Event event) { events.push_back(std::move(event)); });
            const auto target = cleanup.path / "export.pdf";
            auto file = OutputFile::create(target);
            CHECK(file);
            transport.m_export = WorkerSession::PendingExport { std::move(*file), target, 42 };
            const ::paperbox::internal::protocol::NotificationMessage input { ::paperbox::signal::ExportProgressEvent {
                row.job,
                row.completed,
                row.total,
                row.finalizing ? ::paperbox::model::ExportPhase::Finalizing
                               : ::paperbox::model::ExportPhase::CreatingPages,
                { } } };
            const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(input);
            CHECK(bytes);
            ::paperbox::internal::protocol::NotificationMessage decoded;
            CHECK(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded));
            CHECK(transport.handleNotification(decoded));
            CHECK_EQUAL(events.size(), row.accepted ? 1u : 0u);
            if (row.accepted) {
                const auto& progress = std::get<signal::ExportProgressEvent>(events.front());
                CHECK_EQUAL(progress.jobId, row.job);
                CHECK_EQUAL(progress.completed, row.completed);
                CHECK_EQUAL(progress.total, row.total);
                CHECK_EQUAL(progress.phase == ::paperbox::model::ExportPhase::Finalizing, row.finalizing);
            }
            CHECK(!std::filesystem::exists(target)); // progress never publishes output
            transport.completeExport(false, "test failure");
            CHECK_EQUAL(countExportCompletions(events), 1u);
            CHECK_EQUAL(std::get<signal::ExportProgressEvent>(events.back()).phase,
                        ::paperbox::model::ExportPhase::Failed);
            CHECK_EQUAL(std::get<signal::ExportProgressEvent>(events.back()).error, "test failure");
            CHECK(transport.handleNotification(decoded));
            CHECK_EQUAL(events.size(), row.accepted ? 2u : 1u);
        }
    }

    static void exportCompletion(int scenario)
    {
        char pattern[] = "/tmp/paperbox-t07-XXXXXX";
        const char* created = ::mkdtemp(pattern);
        CHECK(created);
        const std::filesystem::path directory(created);

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup() { std::filesystem::remove_all(path); }
        } cleanup { directory };

        const auto target = directory / "export.pdf";
        if (scenario == 4)
            std::filesystem::create_directory(target);
        const auto destination = scenario == 4 ? target / "keep" : target;
        {
            std::ofstream file(destination);
            file << "original";
        }
        const auto source = directory / "source";
        {
            std::ofstream file(source);
        }
        std::vector<Event> events;
        WorkerSession transport([&](Event event) { events.push_back(std::move(event)); });
        CHECK(transport.start({ WORKER_BUILD_PATH, { }, { } }));
        transport.m_sourceFile = InputFile::open(source);
        CHECK(transport.m_sourceFile);
        auto workerChannel = std::move(transport.m_ctrl);
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        transport.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        transport.m_fd.close();
        ::paperbox::internal::ipc::FdChannel descriptors;
        std::string error;
        CHECK(descriptors.listen((directory / "fd.sock").string(), &error));
        CHECK(transport.m_fd.connect((directory / "fd.sock").string(), &error));
        CHECK(descriptors.accept(&error));
        const auto transfer = transport.m_nextTransfer;
        ::paperbox::model::ExportProfile profile;
        profile.id = model::ExportProfileId::SourceWithReferences;
        profile.content = ::paperbox::model::ExportContent::OriginalSource;
        profile.asynchronous = true;
        profile.synchronous = false;
        ::paperbox::internal::protocol::OutputFormatsResponse formats {
            { { "pdf", "application/pdf", { "pdf" }, { profile } } }
        };
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::ResponseMessage { transport.m_nextId, std::move(formats), std::nullopt },
            1000,
            &error));
        ::paperbox::internal::protocol::ResponseMessage response { transport.m_nextId + 1,
                                                                   ::paperbox::internal::protocol::JobResponse { 42 },
                                                                   std::nullopt };
        if (scenario == 2) {
            response.payload = std::monostate { };
            response.error = ::paperbox::internal::protocol::Error { ::paperbox::model::ErrorCode::InvalidRequest,
                                                                     "export",
                                                                     "rejected" };
        }
        const ::paperbox::internal::protocol::NotificationMessage done { ::paperbox::signal::ExportProgressEvent {
            42,
            0,
            0,
            scenario != 3 ? ::paperbox::model::ExportPhase::Succeeded : ::paperbox::model::ExportPhase::Failed,
            "" } };
        bool peerSucceeded = false;
        std::thread worker([&] {
            std::string peerError;
            std::vector<std::byte> bytes;
            if (!::paperbox::internal::ipc::readFrame(peer, &bytes, 1000, &peerError)
                || !::paperbox::internal::ipc::readFrame(peer, &bytes, 1000, &peerError)
                || !::paperbox::internal::ipc::zpp_codec::writeMessage(peer, response, 1000, &peerError))
                return;
            if (scenario == 0) {
                for (const auto phase :
                     { ::paperbox::model::ExportPhase::CreatingPages, ::paperbox::model::ExportPhase::Finalizing }) {
                    if (!::paperbox::internal::ipc::zpp_codec::writeMessage(
                            peer,
                            ::paperbox::internal::protocol::NotificationMessage {
                                ::paperbox::signal::ExportProgressEvent {
                                    42,
                                    phase == ::paperbox::model::ExportPhase::CreatingPages ? 2 : 10,
                                    10,
                                    phase,
                                    { } } },
                            1000,
                            &peerError))
                        return;
                }
            }
            if ((scenario == 0 || scenario == 3 || scenario == 4)
                && !::paperbox::internal::ipc::zpp_codec::writeMessage(peer, done, 1000, &peerError))
                return;
            peerSucceeded = true;
        });
        const auto job =
            transport.submitExport(target, { "pdf", model::ExportProfileId::SourceWithReferences, { }, 0 });
        worker.join();
        CHECK(peerSucceeded);
        transport.service();
        if (scenario == 0) {
            CHECK_EQUAL(events.size(), 3u);
            CHECK_EQUAL(std::get<signal::ExportProgressEvent>(events[0]).phase,
                        ::paperbox::model::ExportPhase::CreatingPages);
            CHECK_EQUAL(std::get<signal::ExportProgressEvent>(events[1]).phase,
                        ::paperbox::model::ExportPhase::Finalizing);
        }
        CHECK_EQUAL(job.has_value(), scenario != 2);
        if (job)
            CHECK_EQUAL(*job, 42u);
        ::paperbox::FileDescriptor output(descriptors.receive(transfer, &error, 1000));
        ::paperbox::FileDescriptor input(descriptors.receive(transfer + 1, &error, 1000));
        CHECK(output && input);
        if (scenario == 1 || scenario >= 5) {
            CHECK(transport.m_export && transport.m_exportDeadline);
            CHECK_EQUAL(countExportCompletions(events), 0u);
            if (scenario == 5) {
                transport.m_exportDeadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
                transport.service();
            } else if (scenario == 8)
                transport.abort();
            else if (scenario == 7) {
                CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
                    peer,
                    ::paperbox::internal::protocol::ResponseMessage {
                        transport.m_nextId, std::monostate { }, std::nullopt },
                    1000,
                    &error));
                CHECK(transport.close());
            } else if (scenario == 9) {
                // Direct reopen keeps a pending export alive on its source snapshot.
                CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
                    peer,
                    ::paperbox::internal::protocol::ResponseMessage {
                        transport.m_nextId,
                        ::paperbox::internal::protocol::OpenResponse { { }, 123, { } },
                        std::nullopt },
                    1000,
                    &error));
                CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(peer, done, 1000, &error));
                CHECK(transport.open(source, { }));
                ::paperbox::FileDescriptor reopened(descriptors.receive(transfer + 2, &error, 1000));
                CHECK(reopened);
            } else if (scenario == 6) {
                CHECK(transport.handleNotification(
                    ::paperbox::internal::protocol::NotificationMessage { ::paperbox::signal::ExportProgressEvent {
                        41, 0, 0, ::paperbox::model::ExportPhase::Succeeded, "" } },
                    &error));
                CHECK_EQUAL(countExportCompletions(events), 0u);
                CHECK(transport.m_export);
            }
            CHECK(transport.handleNotification(done, &error));
        }
        const bool success = scenario == 0 || scenario == 1 || scenario == 6 || scenario == 9;
        const auto expected = scenario == 2 || scenario == 7 ? 0u : 1u;
        CHECK_EQUAL(countExportCompletions(events), expected);
        for (const auto& event : events)
            if (const auto* finished = std::get_if<signal::ExportProgressEvent>(&event); finished && finished->done()) {
                CHECK_EQUAL(finished->jobId, 42u);
                CHECK_EQUAL(finished->phase == ::paperbox::model::ExportPhase::Succeeded, success);
                CHECK_EQUAL(finished->error.empty(), success);
            }
        CHECK(!transport.m_export && !transport.m_exportDeadline);
        std::ifstream file(destination);
        std::string content((std::istreambuf_iterator<char>(file)), { });
        CHECK_EQUAL(content, success ? "" : "original");
        for (const auto& entry : std::filesystem::directory_iterator(directory))
            CHECK(!entry.path().filename().string().starts_with(".paperbox-worker-"));
        CHECK(transport.handleNotification(done, &error));
        CHECK_EQUAL(countExportCompletions(events), expected);
    }

    static void exportCapabilityDisconnect()
    {
        WorkerSession transport([](Event) { });
        CHECK(transport.start({ WORKER_BUILD_PATH, { }, { } }));
        auto workerChannel = std::move(transport.m_ctrl);
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        transport.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        transport.m_sourceFile = InputFile::open(TEST_PDF_PATH);
        CHECK(transport.m_sourceFile);
        ::paperbox::model::ExportProfile profile;
        profile.id = model::ExportProfileId::SourceWithReferences;
        profile.content = ::paperbox::model::ExportContent::OriginalSource;
        profile.asynchronous = true;
        profile.synchronous = false;
        ::paperbox::internal::protocol::OutputFormatsResponse formats {
            { { "pdf", "application/pdf", { "pdf" }, { profile } } }
        };
        std::string error;
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::ResponseMessage { transport.m_nextId, std::move(formats), std::nullopt },
            1000,
            &error));
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::ResponseMessage {
                transport.m_nextId + 1, std::monostate { }, std::nullopt },
            1000,
            &error));
        CHECK(!transport.submitExport("unused.pdf", { "pdf", model::ExportProfileId::SourceWithReferences, { }, 0 }));
        CHECK(!transport.m_sourceFile);
        CHECK(!transport.isConnected());
    }

    static void integration()
    {
        RenderedFrame retained;
        std::byte pixel;
        {
            WorkerConnection connection;
            CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
            CHECK(connection.workerInfo().pid > 0);
            const auto opened = connection.invoke([](WorkerSession& session) {
                const auto document = session.open(TEST_PDF_PATH, { });
                return document && !document->pages.empty();
            });
            CHECK(opened);
            const auto render = [](WorkerSession& session) {
                return session.renderPage({ .width = 160, .height = 160 }).value().frame;
            };
            retained = connection.invoke(render);
            CHECK(retained && retained.width() == 160 && !retained.pixels().empty());
            pixel = retained.pixels().front();
            for (int attempt = 0; attempt < 2; ++attempt) {
                const std::byte* releasedPixels;
                {
                    const auto frame = connection.invoke(render);
                    CHECK(frame);
                    releasedPixels = frame.pixels().data();
                }
                const auto reused = connection.invoke(render);
                CHECK(reused && reused.pixels().data() == releasedPixels);
            }
            ::paperbox::FileDescriptor cancellation(::memfd_create("native-cancel", MFD_CLOEXEC | MFD_ALLOW_SEALING));
            CHECK(cancellation);
            CHECK(::ftruncate(cancellation.get(), ::paperbox::internal::ipc::RenderCookieBytes) == 0);
            CHECK(::fcntl(cancellation.get(), F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) == 0);
            const std::int32_t cancelled = 1;
            CHECK(::pwrite(cancellation.get(), &cancelled, sizeof(cancelled), 0) == sizeof(cancelled));
            CHECK(connection.invoke([&](WorkerSession& session) {
                const auto result = session.renderPage({ .width = 160, .height = 160 }, cancellation.get());
                return !result && result.error().code == model::ErrorCode::Cancelled;
            }));
            // The cancellation's terminal response must be consumed before another
            // RPC.
            CHECK(connection.invoke(render));
            auto text = std::async(std::launch::async, [&] {
                return connection.invoke(
                    [](WorkerSession& session) { return session.extractPageText(0, 72, 72, false).has_value(); });
            });
            auto metadata = std::async(std::launch::async, [&] {
                return connection.invoke([](WorkerSession& session) {
                    session.getDocumentInfo({ "Title" });
                    return session.isConnected();
                });
            });
            CHECK(text.get() && metadata.get());
            // Reentry is rejected rather than blocking the serialized I/O thread.
            CHECK(connection.invoke(
                [&](WorkerSession&) { return !connection.invoke([](WorkerSession&) { return true; }); }));
            CHECK(connection.invoke([](WorkerSession& session) { return session.close(); }));
        }
        CHECK_EQUAL(retained.pixels().front(), pixel);
    }

    static void startupAndIdleDeath()
    {
        WorkerConnection connection;
        CHECK(!connection.start({ "/bin/false", { }, { } }));
        CHECK(!connection.start({ TEST_PDF_PATH, { }, { } })); // existing, non-executable file
        CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
        const auto pid = static_cast<pid_t>(connection.workerInfo().pid);
        CHECK_EQUAL(::kill(pid, SIGKILL), 0);
        bool died = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!died && std::chrono::steady_clock::now() < deadline) {
            if (auto event = connection.waitEvent(std::chrono::milliseconds(100)))
                if (const auto* exit = std::get_if<signal::WorkerDiedEvent>(&*event)) {
                    CHECK(exit->exitCode != 0);
                    died = true;
                }
        }
        CHECK(died);
        int status;
        CHECK_EQUAL(::waitpid(pid, &status, WNOHANG), -1);
        CHECK_EQUAL(errno, ECHILD);
        CHECK(!connection.invoke([](WorkerSession& session) { return session.isConnected(); }));
    }

    static void stopPending()
    {
        WorkerConnection connection;
        CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        ::paperbox::internal::ipc::CtrlChannel workerChannel;
        CHECK(connection.invoke([&](WorkerSession& session) {
            workerChannel = std::move(session.m_ctrl);
            session.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
            session.publishInterrupts();
            return true;
        }));
        auto pending = std::async(std::launch::async, [&] {
            return connection.invoke([](WorkerSession& session) {
                return session.call(::paperbox::internal::protocol::MetadataRequest { });
            });
        });
        std::vector<std::byte> request;
        std::string error;
        CHECK(::paperbox::internal::ipc::readFrame(peer, &request, 1000, &error));
        auto queued =
            std::async(std::launch::async, [&] { return connection.invoke([](WorkerSession&) { return true; }); });
        const auto before = std::chrono::steady_clock::now();
        connection.stop();
        CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(5));
        CHECK(!pending.get());
        CHECK(!queued.get());
        for (const auto& event : connection.takeEvents())
            CHECK(!std::holds_alternative<signal::WorkerDiedEvent>(event));
    }

    static void partialInput()
    {
        WorkerConnection connection;
        CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        ::paperbox::internal::ipc::CtrlChannel workerChannel;
        CHECK(connection.invoke([&](WorkerSession& session) {
            workerChannel = std::move(session.m_ctrl);
            session.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
            session.publishInterrupts();
            return true;
        }));
        std::string error;
        CHECK(::paperbox::internal::ipc::zpp_codec::writeMessage(
            peer,
            ::paperbox::internal::protocol::NotificationMessage { ::paperbox::signal::OcrDoneEvent { 7, 3 } },
            1000,
            &error));
        auto idle = connection.waitEvent(std::chrono::seconds(1));
        CHECK(idle && std::holds_alternative<signal::OcrDoneEvent>(*idle));
        CHECK_EQUAL(std::get<signal::OcrDoneEvent>(*idle).jobId, 7u);
        // Partial idle frames must leave the I/O loop responsive to stop.
        const unsigned char partial[] { 0, 0 };
        CHECK_EQUAL(::write(peer.fd(), partial, sizeof(partial)), 2);
        const auto before = std::chrono::steady_clock::now();
        connection.stop();
        CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(5));
    }

    static void spawnAndBoundedStop()
    {
        char pattern[] = "/tmp/paperbox-spawn-XXXXXX";
        ::paperbox::FileDescriptor probe(::mkstemp(pattern)); // deliberately lacks CLOEXEC
        CHECK(probe);

        struct Cleanup {
            const char* path;

            ~Cleanup() { ::unlink(path); }
        } cleanup { pattern };

        WorkerProcess process;
        std::string error;
        CHECK(process.start("/proc/self/exe", { "--spawn-probe", std::to_string(probe.get()), pattern }, &error));
        const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        char ready = 0;
        while (std::chrono::steady_clock::now() < readyDeadline) {
            if (::pread(probe.get(), &ready, 1, 0) == 1)
                break;
            CHECK(!process.takeExit());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK_EQUAL(ready, 'R');
        const auto pid = process.pid();
        const auto before = std::chrono::steady_clock::now();
        process.stop(); // probe ignores SIGTERM; termination must escalate
        CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(5));
        CHECK_EQUAL(process.pid(), -1);
        int status;
        CHECK_EQUAL(::waitpid(pid, &status, WNOHANG), -1);
        CHECK_EQUAL(errno, ECHILD);
    }

    static void boundedEvents()
    {
        WorkerConnection connection;
        CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
        int sockets[2];
        CHECK_EQUAL(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), 0);
        ::paperbox::internal::ipc::CtrlChannel peer(sockets[1]);
        ::paperbox::internal::ipc::CtrlChannel workerChannel;
        CHECK(connection.invoke([&](WorkerSession& session) {
            workerChannel = std::move(session.m_ctrl);
            session.m_ctrl = ::paperbox::internal::ipc::CtrlChannel(sockets[0]);
            CHECK(session.publishInterrupts());
            return true;
        }));
        auto pending = std::async(std::launch::async, [&] {
            return connection.invoke([](WorkerSession& session) {
                return session.call(::paperbox::internal::protocol::MetadataRequest { });
            });
        });
        std::vector<std::byte> request;
        std::string error;
        CHECK(::paperbox::internal::ipc::readFrame(peer, &request, 1000, &error));
        int sent = 0;
        for (; sent < 300; ++sent)
            if (!::paperbox::internal::ipc::zpp_codec::writeMessage(
                    peer,
                    ::paperbox::internal::protocol::NotificationMessage {
                        ::paperbox::signal::OcrDoneEvent { static_cast<std::uint64_t>(sent), 0 } },
                    1000,
                    &error))
                break;
        CHECK(sent >= 257);
        CHECK(!pending.get());
        const auto events = connection.takeEvents();
        CHECK_EQUAL(events.size(), 2u);
        CHECK(std::get<signal::OperationFailedEvent>(events[0]).code == ::paperbox::model::ErrorCode::ResourceLimit);
        CHECK(std::holds_alternative<signal::WorkerUnavailableEvent>(events[1]));
        CHECK(!connection.invoke([](WorkerSession& session) { return session.isConnected(); }));
    }
};

} // namespace paperbox::host

int main(int argc, char** argv)
{
    if (argc == 4 && std::string_view(argv[1]) == "--spawn-probe") {
        // posix_spawn must close a non-CLOEXEC descriptor from another thread.
        if (::fcntl(std::stoi(argv[2]), F_GETFD) != -1 || errno != EBADF)
            return 2;
        ::signal(SIGTERM, SIG_IGN);
        {
            std::ofstream ready(argv[3]);
            ready << 'R';
        }
        for (;;)
            ::pause();
    }
    using ::paperbox::host::TransportTests;
    try {
        for (int scenario = 0; scenario < 10; ++scenario)
            TransportTests::signingNotifications(scenario);
        for (int scenario = 0; scenario < 8; ++scenario)
            TransportTests::receiveResponse(scenario, scenario <= 1);
        TransportTests::exportProgress();
        TransportTests::publishResponse(0, false, 0);
        TransportTests::publishResponse(1, true, 1);
        TransportTests::publishResponse(1, false, 0);
        TransportTests::publishResponse(2, true, 0);
        for (int scenario = 0; scenario < 10; ++scenario)
            TransportTests::exportCompletion(scenario);
        TransportTests::exportCapabilityDisconnect();
        TransportTests::integration();
        TransportTests::startupAndIdleDeath();
        TransportTests::stopPending();
        TransportTests::partialInput();
        TransportTests::boundedEvents();
        TransportTests::spawnAndBoundedStop();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
