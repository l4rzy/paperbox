// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace paperbox::host {

struct TransportTests {
    static bool disconnectedOperationsFailClosed()
    {
        using namespace ::paperbox;
        std::vector<Event> events;
        WorkerSession session([&](Event event) { events.push_back(std::move(event)); });

        CHECK(!session.isConnected());
        CHECK(session.controlDescriptor() == -1);
        CHECK(!session.workerMemoryBytes());
        CHECK(session.publishInterrupts());
        session.interrupt();
        session.service();

        session.m_workerPid = ::getpid();
        const auto memory = session.workerMemoryBytes();
        CHECK(memory && *memory > 0);
        session.m_workerPid = -1;

        auto opened = session.open("/tmp/paperbox-missing-document", { });
        CHECK(!opened && opened.error().code == model::ErrorCode::Unavailable);
        const std::array<std::byte, 1> documentBytes { std::byte { 1 } };
        auto staged = session.openData(documentBytes, { });
        CHECK(!staged && staged.error().code == model::ErrorCode::Unavailable);
        CHECK(!session.close());
        CHECK(!session.openSourceInput());

        CHECK(session.resolveLink("destination").external == false);

        auto staleRender =
            session.renderPage(PageRenderRequest { .page = 0, .width = 16, .height = 16, .documentEpoch = 99 });
        CHECK(!staleRender && staleRender.error().code == model::ErrorCode::StaleDocument);
        auto invalidRender = session.renderPage(PageRenderRequest { .page = 0, .width = 0, .height = 16 });
        CHECK(!invalidRender && invalidRender.error().code == model::ErrorCode::InvalidRequest);
        auto disconnectedRender = session.renderPage(PageRenderRequest { .page = 0, .width = 16, .height = 16 });
        CHECK(!disconnectedRender && disconnectedRender.error().code == model::ErrorCode::Unavailable);

        auto text = session.extractPageText(0, 72, 72, false);
        CHECK(!text && text.error().code == model::ErrorCode::Unavailable);
        auto invalidOcr = session.submitOcrPage(-1, "eng", 225);
        CHECK(!invalidOcr && invalidOcr.error().code == model::ErrorCode::InvalidRequest);
        auto disconnectedOcr = session.submitOcrPage(0, "eng", 225);
        CHECK(!disconnectedOcr && disconnectedOcr.error().code == model::ErrorCode::Unavailable);
        auto ocrResult = session.takeOcrResult(1);
        CHECK(!ocrResult && ocrResult.error().code == model::ErrorCode::Unavailable);
        CHECK(!session.cancelOcrJobs());
        CHECK(session.fonts(0).empty());
        CHECK(!session.embeddedFiles());
        CHECK(!session.layers());
        CHECK(!session.setLayer(model::SetLayerRequest { 1, 1, true }));
        CHECK(session.getDocumentInfo({ }).values.empty());

        model::Annotation annotation;
        CHECK(!session.addAnnotation(0, annotation));
        CHECK(!session.modifyAnnotation(0, "handle", annotation, true));
        CHECK(!session.removeAnnotation(0, "handle"));
        CHECK(!session.updateForm(model::FormUpdateRequest { "handle", model::FormTextValue { "value" } }));
        CHECK(!session.resetForm(model::FormResetRequest { "handle" }));
        CHECK(!session.clickFormButton(model::FormButtonClickRequest { "handle" }));

        model::DocumentSettings invalidSettings;
        invalidSettings.graphicsAntialiasing = -1;
        auto rejectedSettings = session.applySettings(invalidSettings);
        CHECK(!rejectedSettings && rejectedSettings.error().code == model::ErrorCode::InvalidRequest);
        auto disconnectedSettings = session.applySettings(model::DocumentSettings { });
        CHECK(!disconnectedSettings && disconnectedSettings.error().code == model::ErrorCode::Unavailable);

        auto formats = session.queryOutputFormats();
        CHECK(!formats && formats.error().code == model::ErrorCode::Unavailable);
        auto invalidExport = session.validateExport(model::ExportOptions { }, false);
        CHECK(!invalidExport && invalidExport.error().code == model::ErrorCode::InvalidRequest);
        model::ExportOptions validExport { .formatId = "pdf", .profileId = model::ExportProfileId::Native };
        auto disconnectedExport = session.validateExport(validExport, false);
        CHECK(!disconnectedExport && disconnectedExport.error().code == model::ErrorCode::Unavailable);
        auto submitted = session.submitExport("/tmp/paperbox-session-export.pdf", validExport);
        CHECK(!submitted && submitted.error().code == model::ErrorCode::Unavailable);

        auto missingTarget = session.signToFile({ }, { }, "/nonexistent/paperbox-signing-output.pdf");
        CHECK(missingTarget.result == model::SigningResult::WriteFailed);
        char pattern[] = "/tmp/paperbox-session-sign-XXXXXX";
        CHECK(::mkdtemp(pattern));

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        } cleanup { pattern };

        const auto firstTarget = cleanup.path / "invalid-request.pdf";
        auto invalidSigning = session.signToFile({ }, { }, firstTarget);
        CHECK(invalidSigning.result == model::SigningResult::GenericError);
        ::paperbox::internal::protocol::SignRequest signRequest;
        signRequest.options.page = 0;
        signRequest.options.rectangle = { 0.1, 0.1, 0.5, 0.5 };
        signRequest.options.certificateNickname = "certificate";
        signRequest.options.certificateSubjectCommonName = "Signer";
        auto disconnectedSigning = session.signToFile(signRequest, { }, cleanup.path / "disconnected.pdf");
        CHECK(disconnectedSigning.result == model::SigningResult::WriteFailed);

        std::string signingError;
        const auto noSigningDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        CHECK(!session.handleSignInput({ }, &signingError, noSigningDeadline));
        CHECK(signingError.find("unauthorized") != std::string::npos);
        signingError.clear();
        CHECK(!session.handleNotification(
            ::paperbox::internal::protocol::NotificationMessage { ::paperbox::internal::protocol::SignInput { } },
            &signingError));
        CHECK(signingError.find("unauthorized") != std::string::npos);

        auto noResponse =
            WorkerSession::takeResponse<::paperbox::internal::protocol::PingResponse>(std::nullopt, "ping");
        CHECK(!noResponse && noResponse.error().code == model::ErrorCode::Unavailable);
        ::paperbox::internal::protocol::ResponseMessage failedResponse {
            1,
            std::monostate { },
            ::paperbox::internal::protocol::Error { model::ErrorCode::Internal, "ping", "failed" }
        };
        auto failed = WorkerSession::takeResponse<::paperbox::internal::protocol::PingResponse>(failedResponse, "ping");
        CHECK(!failed && failed.error().message == "failed");
        ::paperbox::internal::protocol::ResponseMessage wrongResponse { 1, std::monostate { }, std::nullopt };
        auto wrong = WorkerSession::takeResponse<::paperbox::internal::protocol::PingResponse>(wrongResponse, "ping");
        CHECK(!wrong && wrong.error().code == model::ErrorCode::Internal);
        ::paperbox::internal::protocol::ResponseMessage goodResponse { 1,
                                                                       ::paperbox::internal::protocol::PingResponse { },
                                                                       std::nullopt };
        auto good = WorkerSession::takeResponse<::paperbox::internal::protocol::PingResponse>(goodResponse, "ping");
        CHECK(good.has_value());

        bool generated = true;
        session.m_pdfSynopsis = std::vector<model::OutlineNode> { model::OutlineNode { .title = "Cached" } };
        session.m_pdfSynopsisGenerated = true;
        auto cached = session.synopsis(true, &generated);
        CHECK(cached && cached->size() == 1 && cached->front().title == "Cached" && generated);
        session.m_pdfSynopsis.reset();

        char cachePattern[] = "/tmp/paperbox-session-cache-XXXXXX";
        CHECK(::mkdtemp(cachePattern));

        struct CacheCleanup {
            std::filesystem::path path;

            ~CacheCleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        } cacheCleanup { cachePattern };

        const auto sourcePath = cacheCleanup.path / "book.epub";
        {
            FILE* source = std::fopen(sourcePath.c_str(), "wb");
            CHECK(source);
            CHECK(std::fwrite("epub", 1, 4, source) == 4);
            std::fclose(source);
        }
        auto source = InputFile::open(sourcePath);
        CHECK(source.has_value());
        session.m_cacheRoot = cacheCleanup.path;
        const auto cachePath = session.epubCachePath(*source);
        CHECK(!cachePath.empty());
        CHECK(session.epubCachePath(*source) == cachePath);
        model::OutlineNode cachedNode;
        cachedNode.title = "Cached EPUB";
        CHECK(caching::epub::Cache::saveOutlineAt(cachePath, { cachedNode }));
        session.m_sourceFile = std::move(*source);
        session.m_useEpubCache = true;
        generated = false;
        auto epubCached = session.synopsis(true, &generated);
        CHECK(epubCached && epubCached->size() == 1 && epubCached->front().title == "Cached EPUB");
        CHECK(!generated);
        session.clearDocumentState();

        session.abandonExport();
        session.completeExport(false, "ignored");
        session.releaseFrameSlot(0, 1, 1);
        session.drainFrameReleases();
        session.processIncomingNotifications();
        return true;
    }

    static bool startFailurePathsAreBounded()
    {
        using namespace ::paperbox;
        WorkerSession session;
        LaunchOptions missing;
        missing.binary = "/nonexistent/paperbox-worker";
        auto missingResult = session.start(missing);
        CHECK(!missingResult && missingResult.error().code == model::ErrorCode::InvalidRequest);

        std::atomic<bool> stopping { true };
        WorkerSession interrupted({ }, { }, &stopping);
        LaunchOptions executable;
        executable.binary = "/proc/self/exe";
        auto interruptedResult = interrupted.start(executable);
        CHECK(!interruptedResult && interruptedResult.error().code == model::ErrorCode::Cancelled);

        char directoryPattern[] = "/tmp/paperbox-session-start-XXXXXX";
        CHECK(::mkdtemp(directoryPattern));

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        } cleanup { directoryPattern };

        LaunchOptions sandboxed;
        sandboxed.binary = "/proc/self/exe";
        sandboxed.bubblewrap = "/nonexistent/bubblewrap";
        sandboxed.tessDataDirectories = { { }, cleanup.path };
        auto sandboxResult = session.start(sandboxed);
        CHECK(!sandboxResult && sandboxResult.error().code == model::ErrorCode::Unavailable);
        CHECK(session.m_sessionDirectory.empty());
        CHECK(session.controlDescriptor() == -1);
        return true;
    }

    static bool pageLinksMoveIntoOwnedEvents()
    {
        std::vector<Event> events;
        WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
        session.m_linkGeneration = 1;
        const ::paperbox::model::Link* originalLinks = nullptr;
        {
            ::paperbox::model::Link link;
            link.right = link.bottom = 1;
            link.target.uri = std::string(256, 'a');
            ::paperbox::internal::protocol::NotificationMessage notification {
                ::paperbox::internal::protocol::PageLinksNotification {
                    1, { ::paperbox::model::PageLinks { 0, { link } } }, false, { } }
            };
            originalLinks = std::get<::paperbox::internal::protocol::PageLinksNotification>(notification.payload)
                                .pages.front()
                                .links.data();
            CHECK(session.handleNotification(std::move(notification)));
        }
        CHECK(events.size() == 1);
        const auto& links = std::get<signal::PageLinksReadyEvent>(events.front()).pages.front().links;
        CHECK(links.data() == originalLinks && links.front().target.uri == std::string(256, 'a'));
        return true;
    }

    static bool stoppedConnectionsWakeOnCommands()
    {
        WorkerSession session;
        CHECK(session.pollTimeout() == -1);
        session.m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        CHECK(session.pollTimeout() == 50);
        session.m_exportDeadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        CHECK(session.pollTimeout() == 0);
        WorkerConnection connection;
        connection.commitSessionReady();
        CHECK(connection.state() == State::Ready);
        connection.stop();
        CHECK(connection.state() == State::Stopped);
        return true;
    }

    static bool validatesPageLinkNotifications()
    {
        enum class Fault { None, Nan, Inverted, UriNul, NegativePage };
        for (const auto fault : { Fault::None, Fault::Nan, Fault::Inverted, Fault::UriNul, Fault::NegativePage }) {
            ::paperbox::model::Link link;
            link.left = link.top = 0;
            link.right = link.bottom = 1;
            if (fault == Fault::Nan)
                link.left = std::numeric_limits<double>::quiet_NaN();
            if (fault == Fault::Inverted)
                link.right = -1;
            if (fault == Fault::UriNul)
                link.target.uri = std::string(1, '\0');
            std::vector<Event> events;
            WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
            session.m_linkGeneration = 1;
            const ::paperbox::internal::protocol::NotificationMessage notification {
                ::paperbox::internal::protocol::PageLinksNotification {
                    1,
                    { ::paperbox::model::PageLinks { fault == Fault::NegativePage ? -1 : 0, { link } } },
                    false,
                    { } }
            };
            std::string error;
            CHECK(session.handleNotification(notification, &error) == (fault == Fault::None));
            CHECK(events.size() == (fault == Fault::None ? 1u : 0u));
            CHECK(error.empty() == (fault == Fault::None));
        }
        return true;
    }

    static bool invalidRendersDoNotTransferDescriptors()
    {
        struct Case {
            int page, width, height;
            std::optional<::paperbox::model::RenderTile> tile;
            bool includeLinks;
        };

        for (const auto& row : { Case { -1, 16, 16, { }, false },
                                 Case { 0, 0, 16, { }, false },
                                 Case { 0, 16, -1, { }, false },
                                 Case { 0, 16, 16, ::paperbox::model::RenderTile { 17, 0, 1, 1 }, false },
                                 Case { 0, 16, 16, { }, true } }) {
            WorkerSession session;
            CHECK(!session.renderPage({ row.page, row.width, row.height, row.tile, row.includeLinks }, 0));
            CHECK(session.m_nextTransfer == 1 && session.m_nextId == 1);
        }
        return true;
    }

    static bool closingDiscardsExportAndStaleCompletion()
    {
        char pattern[] = "/tmp/paperbox-session-XXXXXX";
        CHECK(::mkdtemp(pattern));

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        } cleanup { pattern };

        std::vector<Event> events;
        WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
        const auto target = cleanup.path / "export.pdf";
        auto file = OutputFile::create(target);
        CHECK(file);
        const auto staged = file->stagedPath();
        session.m_export = WorkerSession::PendingExport { std::move(*file), target, 42 };
        session.m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        CHECK(!session.close()); // disconnected close still clears local state
        CHECK(!session.m_export && !session.m_exportDeadline);
        CHECK(!std::filesystem::exists(staged) && !std::filesystem::exists(target));
        CHECK(session.handleNotification(::paperbox::internal::protocol::NotificationMessage {
            ::paperbox::signal::ExportProgressEvent { 42, 0, 0, ::paperbox::model::ExportPhase::Succeeded, { } } }));
        CHECK(events.empty() && !std::filesystem::exists(target));
        return true;
    }
};

} // namespace paperbox::host

int main()
{
    return ::paperbox::host::TransportTests::disconnectedOperationsFailClosed()
            && ::paperbox::host::TransportTests::startFailurePathsAreBounded()
            && ::paperbox::host::TransportTests::invalidRendersDoNotTransferDescriptors()
            && ::paperbox::host::TransportTests::closingDiscardsExportAndStaleCompletion()
            && ::paperbox::host::TransportTests::validatesPageLinkNotifications()
            && ::paperbox::host::TransportTests::pageLinksMoveIntoOwnedEvents()
            && ::paperbox::host::TransportTests::stoppedConnectionsWakeOnCommands()
        ? 0
        : 1;
}
