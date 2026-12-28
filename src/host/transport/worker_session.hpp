// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_HOST_WORKER_SESSION_HPP
#define PAPERBOX_HOST_WORKER_SESSION_HPP

#include "internal/protocol/types.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <paperbox/client.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "host/caching/epub_cache.hpp"
#include "host/io/output_file.hpp"
#include "host/rendering/frame_store.hpp"
#include "host/runtime/process.hpp"
#include "host/signing/signing_authorization.hpp"
#include "internal/transport/ctrl_channel.hpp"
#include "internal/transport/fd_channel.hpp"
#include <functional>
#include <mutex>
#include <paperbox/event.hpp>
#include <paperbox/model/types.hpp>

namespace paperbox::host {

/// Thread-confined document session. WorkerConnection owns its native I/O thread.
class WorkerSession final {
public:
    using EventSink = std::function<void(Event)>;
    explicit WorkerSession(EventSink events = { },
                           std::function<void()> wakeup = { },
                           const std::atomic<bool>* stopping = nullptr);
    ~WorkerSession();
    WorkerSession(const WorkerSession&) = delete;
    WorkerSession& operator=(const WorkerSession&) = delete;
    Result<::paperbox::internal::protocol::PingResponse> start(const LaunchOptions& options);
    /// Safe from any thread: shuts down stable duplicated sockets to wake I/O.
    void interrupt();
    void service();

    int controlDescriptor() const { return m_ctrl.fd(); }

    int pollTimeout() const;
    void stop();
    bool isConnected() const;
    /// Resident memory of the worker process in bytes; nullopt unless the
    /// process is running and its status is readable.
    std::optional<std::uint64_t> workerMemoryBytes() const;
    Result<OpenedDocument> open(const std::filesystem::path& path, const OpenOptions& options);
    Result<OpenedDocument> openData(std::span<const std::byte> data, const OpenOptions& options);
    /// Closes the open document and clears staged input. Abandons any
    /// in-flight background export silently (result discarded, no signal).
    bool close();
    FileDescriptor openSourceInput() const;
    Result<RenderedPage> renderPage(const PageRenderRequest& request, int cancellationFd = -1);
    ::paperbox::model::ResolvedLink resolveLink(const std::string& uri);

    [[nodiscard]] std::uint64_t documentEpoch() const noexcept { return m_documentEpoch.load(); }

    Result<std::vector<model::TextBox>> extractPageText(int page, double dpiX, double dpiY, bool skipAnnots);
    Result<std::uint64_t> submitOcrPage(int page, const std::string& language, int dpi);
    Result<model::OcrResult> takeOcrResult(std::uint64_t id);
    bool cancelOcrJobs();
    std::vector<::paperbox::model::Font> fonts(int page);
    /// Empty collections are successful; nullopt preserves retrieval failure.
    std::optional<std::vector<::paperbox::model::EmbeddedFile>> embeddedFiles();
    /// Empty outlines are successful; nullopt preserves retrieval failure.
    /// Disabling the PDF fallback also bypasses cached generated outlines.
    std::optional<std::vector<::paperbox::model::OutlineNode>> synopsis(bool allowHeuristic = true,
                                                                        bool* generatedSynopsis = nullptr);
    std::optional<::paperbox::model::LayersResponse> layers();
    std::optional<::paperbox::model::LayersResponse> setLayer(const ::paperbox::model::SetLayerRequest& request);
    ::paperbox::model::DocumentMetadata getDocumentInfo(const std::vector<std::string>& keys);
    std::optional<::paperbox::model::AnnotationHandle> addAnnotation(int page,
                                                                     const ::paperbox::model::Annotation& annotation);
    bool modifyAnnotation(int page,
                          const std::string& handle,
                          const ::paperbox::model::Annotation& annotation,
                          bool appearance);
    bool removeAnnotation(int page, const std::string& handle);
    Result<std::vector<model::OutputFormatInfo>> queryOutputFormats();
    Result<void> exportToFile(const std::filesystem::path& target, const model::ExportOptions& options);
    /// Atomic publication follows completion; only advertised background profiles are accepted.
    Result<std::uint64_t> submitExport(const std::filesystem::path& target, const model::ExportOptions& options);
    ::paperbox::model::SignResponse signToFile(::paperbox::internal::protocol::SignRequest request,
                                               SigningProvider provider,
                                               const std::filesystem::path& target);
    std::optional<::paperbox::model::FormUpdateResponse>
    updateForm(const ::paperbox::model::FormUpdateRequest& request);
    std::optional<::paperbox::model::FormUpdateResponse> resetForm(const ::paperbox::model::FormResetRequest& request);
    std::optional<::paperbox::model::FormUpdateResponse>
    clickFormButton(const ::paperbox::model::FormButtonClickRequest& request);
    Result<void> applySettings(const model::DocumentSettings& settings);

private:
    friend struct TransportTests;
    void emitEvent(Event event);
    Result<void> validateExport(const ::paperbox::model::ExportOptions& options, bool asynchronous);
    bool publishInterrupts();

    /// In-flight asynchronous export owned until the completion notification,
    /// the 60s timeout, or session teardown finalizes or discards it.
    struct PendingExport {
        OutputFile file;
        std::filesystem::path target;
        std::uint64_t jobId = 0;
    };

    /// Single completion exit: stops the timer, finalizes or discards the
    /// temporary file, clears the pending export, and emits the result signal.
    void completeExport(bool success, std::string error);
    void abandonExport();

    std::optional<::paperbox::model::LayersResponse>
    requestLayers(::paperbox::internal::protocol::RequestPayload request);
    std::optional<::paperbox::model::FormUpdateResponse>
    requestFormUpdate(::paperbox::internal::protocol::RequestPayload request);
    bool handleSignInput(const ::paperbox::internal::protocol::SignInput& input,
                         std::string* error,
                         std::chrono::steady_clock::time_point deadline);

    /// Memoized for the retained source; reset on open or layout changes.
    std::filesystem::path epubCachePath(const InputFile& source);
    Result<OpenedDocument> openInput(InputFile source, const OpenOptions& options, bool useEpubAcceleratorCache);

    template <class Payload>
    static Result<Payload> takeResponse(std::optional<::paperbox::internal::protocol::ResponseMessage> response,
                                        std::string_view operation)
    {
        if (!response)
            return std::unexpected(
                OperationError { model::ErrorCode::Unavailable, std::string(operation) + ": worker did not respond" });
        if (response->error)
            return std::unexpected(OperationError { response->error->code, std::move(response->error->message) });
        if (auto* payload = std::get_if<Payload>(&response->payload))
            return std::move(*payload);
        return std::unexpected(
            OperationError { model::ErrorCode::Internal, std::string(operation) + ": unexpected worker response" });
    }

    // A request may receive asynchronous notifications while its response is
    // pending; call() serializes that exchange and handles both message kinds.
    // Opt in only when the caller has no existing error presentation.
    std::optional<::paperbox::internal::protocol::ResponseMessage>
    call(::paperbox::internal::protocol::RequestPayload payload, bool reportFailure = false);
    // Reads inline notifications until the expected response arrives. A single
    // absolute deadline covers the entire receive loop; failures abort the session.
    std::optional<::paperbox::internal::protocol::ResponseMessage>
    receiveResponse(std::uint64_t requestId, std::chrono::steady_clock::time_point deadline);
    void processIncomingNotifications();
    bool
    handleNotification(::paperbox::internal::protocol::NotificationMessage notification,
                       std::string* error = nullptr,
                       std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max());
    void drainFrameReleases();
    void releaseFrameSlot(std::uint64_t session, std::uint64_t slotId, std::uint64_t leaseId);
    void abort();
    void clearDocumentState();
    void cleanupSession();

    WorkerProcess m_process;
    int m_workerPid = -1;
    ::paperbox::internal::ipc::CtrlChannel m_ctrl;
    ::paperbox::internal::ipc::FdChannel m_fd;
    std::mutex m_interruptMutex;
    ::paperbox::FileDescriptor m_interruptControl, m_interruptDescriptors;
    EventSink m_events;
    std::function<void()> m_wakeup;
    const std::atomic<bool>* m_stopping;
    std::filesystem::path m_sessionDirectory;
    SigningAuthorization m_signingAuthorization;
    SigningProvider m_signingProvider;
    ::paperbox::model::DocumentSettings m_settings;
    // Memoized EPUB cache path and the identity it was derived from.
    std::filesystem::path m_cacheRoot;
    std::optional<std::filesystem::path> m_epubCachePath;
    std::optional<caching::Bytes> m_epubCacheLayoutKey;
    std::optional<PendingExport> m_export;
    std::optional<std::chrono::steady_clock::time_point> m_exportDeadline;
    FrameStore m_frames;
    std::uint64_t m_nextId = 1, m_nextTransfer = 1, m_linkGeneration = 0;
    std::atomic<std::uint64_t> m_documentEpoch { 0 };
    std::uint64_t m_frameSession = 0;
    std::optional<std::chrono::steady_clock::time_point> m_pageLinksStartedAt;
    bool m_intentionalStop = true;
    bool m_inFlight = false;
    bool m_useEpubCache = false;
    // Retain the exact opened source for background jobs and PDF TOC identity
    // (also covers openData). The original pathname may be replaced or deleted.
    std::optional<InputFile> m_sourceFile;
    int m_pdfPageCount = 0;
    std::optional<std::vector<::paperbox::model::OutlineNode>> m_pdfSynopsis;
    bool m_pdfSynopsisGenerated = false;
};

} // namespace paperbox::host

#endif // PAPERBOX_HOST_WORKER_SESSION_HPP
