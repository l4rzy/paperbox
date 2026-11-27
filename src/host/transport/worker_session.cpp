// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_session.hpp"
#include "host/caching/pdf_toc_cache.hpp"
#include "host/runtime/process_memory.hpp"
#include "internal/logging/logging.hpp"
#include "internal/model/validation_helpers.hpp"
#include "host/transport/request_timeout.hpp"
#include "internal/protocol/validation.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/limits.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace paperbox::host {

using namespace paperbox::model;
using namespace ::paperbox::internal::protocol;
namespace timeout = ::paperbox::internal::ipc::timeout;

WorkerSession::WorkerSession(EventSink events, std::function<void()> wakeup, const std::atomic<bool>* stopping)
    : m_events(std::move(events)), m_wakeup(std::move(wakeup)), m_stopping(stopping)
{
}

WorkerSession::~WorkerSession() { stop(); }

void WorkerSession::emitEvent(Event event)
{
    if (m_events)
        m_events(std::move(event));
}

bool WorkerSession::publishInterrupts()
{
    const std::lock_guard lock(m_interruptMutex);
    m_interruptControl.reset(m_ctrl.valid() ? ::fcntl(m_ctrl.fd(), F_DUPFD_CLOEXEC, 3) : -1);
    m_interruptDescriptors.reset(m_fd.valid() ? ::fcntl(m_fd.fd(), F_DUPFD_CLOEXEC, 3) : -1);
    return (!m_ctrl.valid() || m_interruptControl) && (!m_fd.valid() || m_interruptDescriptors);
}

void WorkerSession::interrupt()
{
    const std::lock_guard lock(m_interruptMutex);
    if (m_interruptControl)
        ::shutdown(m_interruptControl.get(), SHUT_RDWR);
    if (m_interruptDescriptors)
        ::shutdown(m_interruptDescriptors.get(), SHUT_RDWR);
}

bool WorkerSession::start(const LaunchOptions& options, PingResponse* workerInfo)
{
    stop();
    m_cacheRoot = options.cacheRoot;
    const auto stopped = [&] { return m_stopping && m_stopping->load(); };
    const auto fail = [&] {
        cleanupSession();
        return false;
    };
    auto binary = WorkerProcess::findBinary(options.binary);
    if (binary.empty() || stopped())
        return fail();
    if (!options.bubblewrap.empty()) {
        std::error_code error;
        binary = std::filesystem::canonical(binary, error);
        if (error)
            return fail();
    }
    auto root = temporaryDirectory();
    if (root.empty())
        return fail();
    auto pattern = (root / ("worker-" + std::to_string(::getpid()) + "-XXXXXX")).string();
    const char* directory = ::mkdtemp(pattern.data());
    if (!directory)
        return fail();
    m_sessionDirectory = directory;
    const auto control = m_sessionDirectory / "ctrl.sock";
    const auto descriptors = m_sessionDirectory / "fd.sock";
    std::string error;
    if (!m_fd.listen(descriptors.string(), &error))
        return fail();
    std::vector<std::string> arguments{"--socket", control.string(), "--fd-socket", descriptors.string()};
    std::vector<std::filesystem::path> tessDataDirectories;
    for (const auto& path : options.tessDataDirectories) {
        if (path.empty())
            continue;
        if (options.bubblewrap.empty()) {
            arguments.insert(arguments.end(), {"--tessdata-dir", path.string()});
        } else {
            std::error_code ec;
            const auto absolute = std::filesystem::absolute(path, ec).lexically_normal();
            if (ec)
                return fail();
            tessDataDirectories.push_back(absolute);
            arguments.insert(arguments.end(), {"--tessdata-dir", absolute.string()});
        }
    }
    if (stopped())
        return fail();
    if (options.bubblewrap.empty()) {
        if (m_process.start(binary, arguments, &error))
            m_workerPid = m_process.pid();
    } else {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        m_workerPid = m_process.startBubblewrap(options.bubblewrap, binary, std::move(arguments), m_sessionDirectory,
                                                tessDataDirectories, deadline, &error);
    }
    if (m_workerPid <= 0) {
        PAPERBOX_LOG(warning, "paperbox::host", "could not launch worker " + binary.string() + ": " + error);
        return fail();
    }
    bool accepted = false;
    const auto fdDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout::FdChannelTimeoutMs);
    while (!stopped() && std::chrono::steady_clock::now() < fdDeadline && !m_process.takeExit()) {
        if (m_fd.accept(&error, m_workerPid, 25)) {
            accepted = true;
            break;
        }
    }
    if (!accepted)
        return fail();
    if (!publishInterrupts())
        return fail();
    const auto controlDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!stopped() && std::chrono::steady_clock::now() < controlDeadline && !m_process.takeExit()) {
        if (m_ctrl.connect(control.string(), m_workerPid, &error, 25))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!m_ctrl.valid() || stopped())
        return fail();
    if (!publishInterrupts())
        return fail();
    auto pong = call(PingRequest{std::string(::paperbox::internal::ipc::COMPAT)});
    if (!pong || pong->error || stopped())
        return fail();
    const auto* info = std::get_if<PingResponse>(&pong->payload);
    if (!info || info->compat != ::paperbox::internal::ipc::COMPAT || info->pid != m_workerPid)
        return fail();
    if (!options.bubblewrap.empty() && info->sandbox.profile != "paperbox.linux.bwrap.v1")
        return fail();
    if (workerInfo)
        *workerInfo = *info;
    m_intentionalStop = false;
    m_frames.start(m_frameSession, m_wakeup);
    return true;
}

int WorkerSession::pollTimeout() const
{
    if (!m_exportDeadline)
        // A stopped session has nothing to supervise; commands wake eventfd.
        return m_process.pid() > 0 ? 50 : -1;
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(*m_exportDeadline - std::chrono::steady_clock::now())
            .count();
    return static_cast<int>(std::clamp<std::int64_t>(remaining, 0, 50));
}

void WorkerSession::service()
{
    if (auto code = m_process.takeExit()) {
        const bool notify = !m_intentionalStop && !(m_stopping && m_stopping->load());
        m_intentionalStop = true;
        cleanupSession();
        if (notify)
            emitEvent(signal::WorkerDiedEvent{*code});
        return;
    }
    if (m_exportDeadline && std::chrono::steady_clock::now() >= *m_exportDeadline)
        completeExport(false, "export timed out");
    if (isConnected())
        processIncomingNotifications();
    if (isConnected())
        drainFrameReleases();
}

void WorkerSession::drainFrameReleases()
{
    for (const auto& release : m_frames.takeReleases())
        releaseFrameSlot(release.session, release.slotId, release.leaseId);
}

void WorkerSession::releaseFrameSlot(std::uint64_t session, std::uint64_t slotId, std::uint64_t leaseId)
{
    if (session != m_frameSession || !isConnected())
        return;
    const auto response = call(ReleaseFrameSlotRequest{slotId, leaseId});
    if (!response || response->error)
        PAPERBOX_LOG(warning, "paperbox::host", "could not release render frame slot");
}

void WorkerSession::clearDocumentState()
{
    ++m_documentEpoch;
    m_useEpubCache = false;
    m_sourceFile.reset();
    m_pdfPageCount = 0;
    m_pdfSynopsis.reset();
    m_epubCachePath.reset();
    m_epubCacheLayoutKey.reset();
}

void WorkerSession::cleanupSession()
{
    ++m_frameSession;
    m_frames.close();
    {
        const std::lock_guard lock(m_interruptMutex);
        m_interruptControl.reset();
        m_interruptDescriptors.reset();
    }
    m_ctrl.close();
    m_fd.close();
    m_process.stop();
    m_workerPid = -1;
    clearDocumentState();
    if (!m_sessionDirectory.empty()) {
        ::unlink((m_sessionDirectory / "ctrl.sock").c_str());
        ::unlink((m_sessionDirectory / "fd.sock").c_str());
        ::rmdir(m_sessionDirectory.c_str());
        m_sessionDirectory.clear();
    }
    m_signingAuthorization = {};
    m_signingProvider = {};
    m_inFlight = false;
    if (m_export)
        completeExport(false, "worker terminated");
#ifdef PAPERBOX_DEBUG_ENABLED
    m_pageLinksStartedAt.reset();
#endif
}

void WorkerSession::stop()
{
    m_intentionalStop = true;
    cleanupSession();
}

void WorkerSession::abort()
{
    const bool notify = !m_intentionalStop && !(m_stopping && m_stopping->load());
    cleanupSession();
    m_intentionalStop = true;
    if (notify)
        emitEvent(signal::WorkerDiedEvent{-1});
}

bool WorkerSession::isConnected() const { return m_ctrl.valid() && m_process.pid() > 0; }

std::optional<std::uint64_t> WorkerSession::workerMemoryBytes() const
{
    return m_workerPid > 0 ? processResidentBytes(m_workerPid) : std::nullopt;
}

// =============================================================================
// Document Opening, Caching & Closing
// =============================================================================

std::filesystem::path WorkerSession::epubCachePath(const InputFile& source)
{
    if (m_cacheRoot.empty())
        return {};
    const auto layoutKey = caching::epub::Cache::layoutKey(m_settings);
    if (m_epubCachePath && m_epubCacheLayoutKey && *m_epubCacheLayoutKey == layoutKey)
        return *m_epubCachePath;

    const auto cachePath = caching::epub::Cache::cacheFilePath(m_cacheRoot, source.path(), m_settings);
    if (cachePath.empty())
        return {};

    m_epubCachePath = cachePath;
    m_epubCacheLayoutKey = layoutKey;
    return cachePath;
}

OpenStatus WorkerSession::open(const std::filesystem::path& path, const std::string& password,
                               std::vector<PageInfo>* pages, DocumentType type)
{
    auto source = InputFile::open(path);
    if (!source)
        return OpenStatus::Failed;
    return openInput(std::move(*source), password, pages, type, true);
}

OpenStatus WorkerSession::openInput(InputFile source, const std::string& password, std::vector<PageInfo>* pages,
                                    DocumentType type, bool useEpubAcceleratorCache)
{
#ifdef PAPERBOX_DEBUG_ENABLED
    const auto pageLinksStartedAt = std::chrono::steady_clock::now();
#endif
    const bool cacheEpub = useEpubAcceleratorCache && type == DocumentType::Epub;
    const auto cachePath = cacheEpub ? caching::epub::Cache::cacheFilePath(m_cacheRoot, source.path(), m_settings)
                                     : std::filesystem::path{};
    std::vector<std::uint8_t> accelerator;
    if (auto cached = caching::epub::Cache::loadAt(cachePath); cached && cached->accelerator)
        accelerator = std::move(*cached->accelerator);
    OpenRequest req{{m_nextTransfer++}, source.path().filename().string(), password, type, accelerator};
    std::string error;
    if (!m_fd.send(req.file.transferId, source.descriptor(), &error))
        return OpenStatus::Failed;
    // A pending export owns a snapshot of its source and survives a direct
    // reopen. Explicit close() still abandons publication of that export.
    m_epubCachePath.reset();
    m_epubCacheLayoutKey.reset();
    m_useEpubCache = false;
    m_linkGeneration = 0;
    m_pdfSynopsis.reset();
    m_sourceFile.reset();
    m_pdfPageCount = 0;
#ifdef PAPERBOX_DEBUG_ENABLED
    m_pageLinksStartedAt = pageLinksStartedAt;
#endif
    auto response = call(std::move(req));
    if (!response || response->error) {
        if (response && response->error)
            PAPERBOX_LOG(warning, "paperbox::host", std::string("open failed: ") + response->error->message);
        else
            PAPERBOX_LOG(warning, "paperbox::host", "open produced no response");
        return response && response->error && response->error->code == ErrorCode::PermissionDenied
                   ? OpenStatus::NeedsPassword
                   : OpenStatus::Failed;
    }
    auto* opened = std::get_if<OpenResponse>(&response->payload);
    if (!opened || !isConnected())
        return OpenStatus::Failed;
    m_frames.clearMappings();
    if (!cachePath.empty()) {
        m_epubCachePath = cachePath;
        m_epubCacheLayoutKey = caching::epub::Cache::layoutKey(m_settings);
        if (!opened->epubAccelerator.empty() && opened->epubAccelerator != accelerator)
            (void)caching::epub::Cache::saveAcceleratorAt(cachePath, opened->epubAccelerator);
    }
    if (type == DocumentType::Pdf) {
        m_pdfPageCount = static_cast<int>(opened->pages.size());
    }
    if (pages)
        *pages = std::move(opened->pages);
    m_sourceFile = std::move(source);
    m_useEpubCache = cacheEpub;
    return OpenStatus::Success;
}

OpenStatus WorkerSession::openData(std::span<const std::byte> data, const std::string& password,
                                   std::vector<PageInfo>* pages, DocumentType type)
{
    auto source = InputFile::stage(data, m_sessionDirectory);
    if (!source)
        return OpenStatus::Failed;
    return openInput(std::move(*source), password, pages, type, false);
}

FileDescriptor WorkerSession::openSourceInput() const
{
    return m_sourceFile ? m_sourceFile->openReader() : FileDescriptor{};
}

bool WorkerSession::close()
{
    // Abandon before the close RPC: call() also drains notifications, so an
    // export completing during that exchange must already be stale. Remove
    // its temporary file and stop its timer without emitting a signal that
    // could be attributed to the next document. The worker finishes on its
    // own; its late notification is discarded by the jobId check.
    abandonExport();
    // Document state belongs to the worker, while staged input belongs to the
    // host; clear both even when the close RPC fails.
    auto response = call(CloseRequest{});
    if (response && !response->error)
        m_frames.clearMappings();
    clearDocumentState();
    m_linkGeneration = 0;
#ifdef PAPERBOX_DEBUG_ENABLED
    m_pageLinksStartedAt.reset();
#endif
    return response && !response->error;
}

// =============================================================================
// Page Rendering & Text Extraction
// =============================================================================

::paperbox::model::ResolvedLink WorkerSession::resolveLink(const std::string& uri)
{
    auto response = call(::paperbox::internal::protocol::ResolveLinkRequest{uri, m_linkGeneration});
    if (response && !response->error)
        if (const auto* resolved = std::get_if<::paperbox::internal::protocol::ResolveLinkResponse>(&response->payload))
            return resolved->target;
    return {};
}

RenderedFrame WorkerSession::render(int page, int width, int height, const std::optional<RenderTile>& rect,
                                    int cancellationFd, ::paperbox::model::RenderLinks* links)
{
    // Validate before sending the cookie: a rejected request would leave its
    // unclaimed descriptor queued on the worker's FD channel.
    RenderRequest request{page, width, height, std::nullopt};
    request.includeLinks = links != nullptr;
    request.generation = m_linkGeneration;
    request.tile = rect;
    if (!isValidRenderRequest(request))
        return {};
    if (cancellationFd >= 0) {
        request.cancelTransferId = m_nextTransfer++;
        std::string error;
        if (!m_fd.send(request.cancelTransferId, cancellationFd, &error)) {
            PAPERBOX_LOG(warning, "paperbox::host", "could not send render cancellation cookie: " + error);
            return {};
        }
    }

    // A lost or rejected request returns
    // an empty image, and the payload must come back as a RenderResponse.
    const auto id = m_nextId;
    auto response = call(request);
    if (!response || response->error)
        return {};
    auto* render = std::get_if<RenderResponse>(&response->payload);
    if (!render)
        return {};

    if (links && render->links && render->links->generation == m_linkGeneration) {
        if (::paperbox::model::isValidRenderLinks(*render->links))
            *links = std::move(*render->links);
        else
            *links = ::paperbox::model::RenderLinks{m_linkGeneration, {}, "invalid render link metadata"};
    }

    // The native store owns descriptor validation, mappings, and leases. The
    // Qt client wraps the validated pixels without taking over their lifetime.
    std::string error;
    const int descriptor = render->frame.transferId ? m_fd.receive(render->frame.transferId, &error) : -1;
    auto frame = m_frames.acquire(render->frame, id, descriptor, &error);
    if (!frame)
        PAPERBOX_LOG(warning, "paperbox::host", "could not acquire render frame: " + error);
    return frame;
}

std::vector<TextBox> WorkerSession::getTextBoxesForPage(int page, double dpiX, double dpiY, bool skipAnnots,
                                                        bool* success)
{
    if (success)
        *success = false;
    auto response = call(TextBoxesRequest{page, dpiX, dpiY, skipAnnots});
    if (!response || response->error)
        return {};
    if (auto* boxes = std::get_if<TextBoxesResponse>(&response->payload)) {
        if (success)
            *success = true;
        return std::move(boxes->boxes);
    }
    return {};
}

// =============================================================================
// OCR Input Transfer & Job Control
// =============================================================================

std::optional<ResponseMessage> WorkerSession::requestOcr(int page, const std::string& language, int dpi)
{
    // The request must be known valid before transferring the
    // document descriptor: the worker pre-validates this payload and would
    // reject it before reading the FD, stranding it on the channel.
    OcrPageRequest request{{m_nextTransfer}, page, dpi, language};
    if (!isValidOcrPageRequest(request))
        return std::nullopt;

    auto input = m_sourceFile ? m_sourceFile->openReader() : ::paperbox::FileDescriptor{};
    if (!input)
        return std::nullopt;
    const auto transfer = m_nextTransfer++;
    std::string error;
    if (!m_fd.send(transfer, input.get(), &error))
        return std::nullopt;
    request.file.transferId = transfer;
    return call(std::move(request));
}

std::optional<std::uint64_t> WorkerSession::startOcrPage(int page, const std::string& language, int dpi)
{
    auto response = requestOcr(page, language, dpi);
    if (!response || response->error)
        return std::nullopt;
    if (auto* job = std::get_if<JobResponse>(&response->payload))
        return job->jobId;
    return std::nullopt;
}

OcrResult WorkerSession::ocrResult(std::uint64_t id)
{
    auto response = call(OcrResultRequest{id});
    if (!response || response->error)
        return {};
    if (auto* result = std::get_if<OcrResponse>(&response->payload))
        return std::move(result->result);
    return {};
}

bool WorkerSession::cancelOcrJobs()
{
    const auto response = call(CancelOcrJobsRequest{});
    return response && !response->error;
}

// =============================================================================
// Document Inspection & Layers
// =============================================================================

std::vector<Font> WorkerSession::fonts(int page)
{
    auto response = call(FontsRequest{page});
    if (!response || response->error)
        return {};
    if (auto* value = std::get_if<FontsResponse>(&response->payload))
        return std::move(value->fonts);
    return {};
}

std::optional<std::vector<EmbeddedFile>> WorkerSession::embeddedFiles()
{
    auto response = call(EmbeddedFilesRequest{}, /*reportFailure=*/true);
    if (!response || response->error)
        return std::nullopt;
    if (auto* value = std::get_if<EmbeddedFilesResponse>(&response->payload))
        return std::move(value->files);
    return std::nullopt;
}

std::optional<std::vector<OutlineNode>> WorkerSession::synopsis(bool allowHeuristic, bool* generatedSynopsis)
{
    if (generatedSynopsis)
        *generatedSynopsis = false;
    if (allowHeuristic && m_pdfSynopsis) {
        if (generatedSynopsis)
            *generatedSynopsis = m_pdfSynopsisGenerated;
        return *m_pdfSynopsis;
    }
    if (m_useEpubCache && m_sourceFile) {
        if (const auto cached = caching::epub::Cache::loadAt(epubCachePath(*m_sourceFile)); cached && cached->outline) {
            return *cached->outline;
        }
    }
    auto response = call(SynopsisRequest{}, /*reportFailure=*/true);
    if (!response || response->error)
        return std::nullopt;
    if (auto* value = std::get_if<OutlineResponse>(&response->payload)) {
        if (m_sourceFile && m_pdfPageCount > 0) {
            // Embedded outlines take precedence and avoid hashing/scanning.
            if (!value->nodes.empty()) {
                m_pdfSynopsis = std::move(value->nodes);
                m_pdfSynopsisGenerated = false;
                return *m_pdfSynopsis;
            }
            // Disabled policy bypasses generated results in memory and on disk.
            if (!allowHeuristic)
                return std::vector<OutlineNode>{};
            const auto cachePath = caching::pdf::tocCachePath(m_cacheRoot, m_sourceFile->descriptor());
            if (auto cached = caching::pdf::loadToc(cachePath, m_pdfPageCount)) {
                m_pdfSynopsis = std::move(*cached);
                m_pdfSynopsisGenerated = true;
                if (generatedSynopsis)
                    *generatedSynopsis = true;
                return *m_pdfSynopsis;
            }
            auto generated = call(SynopsisRequest{true}, /*reportFailure=*/true);
            // call() can drain a worker disconnect and clear the PDF source.
            if (!generated || generated->error || !m_sourceFile)
                return std::nullopt;
            auto* outline = std::get_if<OutlineResponse>(&generated->payload);
            if (!outline)
                return std::nullopt;
            m_pdfSynopsis = std::move(outline->nodes);
            m_pdfSynopsisGenerated = true;
            if (generatedSynopsis)
                *generatedSynopsis = true;
            // Recheck source identity before persisting a completed scan.
            if (!cachePath.empty() && caching::pdf::tocCachePath(m_cacheRoot, m_sourceFile->descriptor()) == cachePath)
                (void)caching::pdf::saveToc(cachePath, m_pdfPageCount, *m_pdfSynopsis);
            return *m_pdfSynopsis;
        }
        if (m_useEpubCache && m_sourceFile)
            (void)caching::epub::Cache::saveOutlineAt(epubCachePath(*m_sourceFile), value->nodes);
        return std::move(value->nodes);
    }
    return std::nullopt;
}

std::optional<LayersResponse> WorkerSession::layers() { return requestLayers(LayersRequest{}); }

std::optional<LayersResponse> WorkerSession::setLayer(const SetLayerRequest& request) { return requestLayers(request); }

std::optional<LayersResponse> WorkerSession::requestLayers(RequestPayload request)
{
    auto response = call(std::move(request));
    if (!response || response->error)
        return std::nullopt;
    if (auto* layers = std::get_if<LayersResponse>(&response->payload); layers && isValidLayersResponse(*layers))
        return std::move(*layers);
    return std::nullopt;
}

DocumentMetadata WorkerSession::getDocumentInfo(const std::vector<std::string>& keys)
{
    auto response = call(MetadataRequest{keys});
    if (!response || response->error)
        return {};
    if (auto* value = std::get_if<MetadataResponse>(&response->payload))
        return std::move(value->metadata);
    return {};
}

// =============================================================================
// Annotation Mutations
// =============================================================================

std::optional<AnnotationHandle> WorkerSession::addAnnotation(int page, const Annotation& annotation)
{
    auto response = call(AnnotationAddRequest{page, annotation}, true);
    if (!response || response->error)
        return std::nullopt;
    if (auto* value = std::get_if<AnnotationResponse>(&response->payload))
        return value->handle;
    return std::nullopt;
}

bool WorkerSession::modifyAnnotation(int page, const std::string& handle, const Annotation& annotation, bool appearance)
{
    auto response = call(AnnotationModifyRequest{{page, {handle}, annotation, appearance}}, true);
    return response && !response->error;
}

bool WorkerSession::removeAnnotation(int page, const std::string& handle)
{
    auto response = call(AnnotationRemoveRequest{page, {handle}}, true);
    return response && !response->error;
}

// =============================================================================
// Form Mutations
// =============================================================================

std::optional<FormUpdateResponse> WorkerSession::updateForm(const FormUpdateRequest& request)
{
    return requestFormUpdate(request);
}

std::optional<FormUpdateResponse> WorkerSession::resetForm(const FormResetRequest& request)
{
    return requestFormUpdate(request);
}

std::optional<FormUpdateResponse> WorkerSession::clickFormButton(const FormButtonClickRequest& request)
{
    return requestFormUpdate(request);
}

std::optional<FormUpdateResponse> WorkerSession::requestFormUpdate(RequestPayload request)
{
    auto response = call(std::move(request));
    if (!response)
        return std::nullopt;
    if (auto* update = std::get_if<FormUpdateResponse>(&response->payload))
        return std::move(*update);
    return std::nullopt;
}

// =============================================================================
// Document Settings
// =============================================================================

bool WorkerSession::setSettings(const DocumentSettings& settings)
{
    if (!isValidDocumentSettings(settings))
        return false;
    auto response = call(SettingsRequest{settings});
    if (!response || response->error)
        return false;
    m_settings = settings;
    return true;
}

// =============================================================================
// Request Dispatch & Notification Processing
// =============================================================================

std::optional<ResponseMessage> WorkerSession::call(RequestPayload payload, bool reportFailure)
{
    const auto* exportRequest = std::get_if<ExportRequest>(&payload);
    const bool deferNotifications = exportRequest && exportRequest->asynchronous;
    // Phase 1: verify serialization preconditions. The protocol permits one
    // synchronous request at a time, so a disconnected transport bails out and a
    // reentrant or concurrent call aborts the session rather than interleaving.
    if (!isConnected())
        return {};

    if (m_inFlight) {
        PAPERBOX_LOG(critical, "paperbox::host", "concurrent or reentrant RPC call detected; aborting transport");
        abort();
        return {};
    }

    std::optional<ResponseMessage> response;
    {
        // Phase 2: suspend idle dispatch and take in-flight ownership. Notifications
        // stop being delivered out-of-band; the scope guard restores the
        // transport's serialized state and re-enables them on every exit path.
        m_inFlight = true;

        struct InFlightGuard {
            WorkerSession* transport;

            ~InFlightGuard()
            {
                // Re-enable idle notifications only after the response exchange
                // has fully restored the transport's serialized state.
                transport->m_signingAuthorization = {};
                transport->m_signingProvider = {};
                transport->m_inFlight = false;
            }
        } guard{this};

        // Phase 3: build and write the request. The id comes from the monotonic
        // counter used to correlate the upcoming response; the write itself is
        // bounded by the control-write timeout.
        if (std::holds_alternative<OpenRequest>(payload))
            ++m_documentEpoch;
        const auto id = m_nextId++;
        RequestMessage request{id, std::move(payload)};
        if (const auto* sign = std::get_if<SignRequest>(&request.payload))
            m_signingAuthorization = {id, sign->options.certificateNickname};
        PAPERBOX_LOG(debug, "Host -> Worker", ::paperbox::internal::ipc::debug::request(request, true));
        std::string error;
        if (!::paperbox::internal::ipc::zpp_codec::writeMessage(m_ctrl, request, timeout::ControlWriteMs, &error,
                                                                "host")) {
            PAPERBOX_LOG(warning, "paperbox::host", "request write failed: " + error + "; aborting transport");
            abort();
            return {};
        }

        // Phase 4: receive the matching response, then publish it before the guard
        // restores idle dispatch. Buffered notifications are drained afterward.
        const auto started = std::chrono::steady_clock::now();
        const auto deadline = started + std::chrono::milliseconds(requestTimeoutFor(request.payload));
        response = receiveResponse(id, deadline);
        if (!response)
            return {};
        if (reportFailure && response->error && response->error->code != ErrorCode::Cancelled)
            emitEvent(signal::OperationFailedEvent{response->error->message, response->error->code});
        if (!response->error && std::holds_alternative<OpenRequest>(request.payload)) {
            // Publish the generation before draining queued link notifications.
            if (const auto* opened = std::get_if<OpenResponse>(&response->payload))
                m_linkGeneration = opened->linkGeneration;
        }
#ifdef PAPERBOX_DEBUG_ENABLED
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        PAPERBOX_LOG(debug, "Host <- Worker",
               ::paperbox::internal::ipc::debug::response(*response, true) + " elapsedMs=" + std::to_string(elapsed));
#endif
    }

    // Dispatch outside the guard destructor so exceptions can propagate normally.
    if (!deferNotifications && isConnected())
        processIncomingNotifications();
    return response;
}

std::optional<ResponseMessage> WorkerSession::receiveResponse(std::uint64_t requestId,
                                                              std::chrono::steady_clock::time_point deadline)
{
    const auto abortWith = [&](const std::string& reason, bool critical = false) -> std::optional<ResponseMessage> {
        if (critical)
            PAPERBOX_LOG(critical, "paperbox::host", reason + "; aborting transport");
        else
            PAPERBOX_LOG(warning, "paperbox::host", reason + "; aborting transport");
        abort();
        return {};
    };

    // Inline notifications consume the same deadline as the pending response.
    std::string error;
    for (;;) {
        if (m_stopping && m_stopping->load())
            return abortWith("request interrupted");
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0)
            return abortWith("request timed out id=" + std::to_string(requestId));

        std::vector<std::byte> frame;
        if (!::paperbox::internal::ipc::readFrame(m_ctrl, &frame, static_cast<int>(remaining), &error))
            return abortWith("response read failed: " + error);

        PAPERBOX_LOG(debug, "paperbox::host", "read frame bytes=" + std::to_string(frame.size()));
        ResponseMessage response;
        if (::paperbox::internal::ipc::zpp_codec::decode(frame, &response, &error)) {
            if (response.id == requestId)
                return response;
            return abortWith("protocol stream desynchronization: expected response id=" + std::to_string(requestId) +
                                 " but received id=" + std::to_string(response.id),
                             true);
        }

        NotificationMessage notification;
        if (!::paperbox::internal::ipc::zpp_codec::decode(frame, &notification, &error))
            return abortWith("protocol message decode failed: " + error, true);

        if (!handleNotification(std::move(notification), &error, deadline))
            return abortWith(error);
    }
}

bool WorkerSession::handleNotification(NotificationMessage notification, std::string* error,
                                       std::chrono::steady_clock::time_point deadline)
{
    // Notifications are worker-to-host events. Signing input is the only
    // notification that requires a reply on the same control channel.
#ifdef PAPERBOX_DEBUG_ENABLED
    std::int64_t elapsedMs = -1;
    if (const auto* links = std::get_if<PageLinksNotification>(&notification.payload);
        links && links->generation == m_linkGeneration && m_pageLinksStartedAt) {
        elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                          *m_pageLinksStartedAt)
                        .count();
        m_pageLinksStartedAt.reset();
    }
    auto detail = ::paperbox::internal::ipc::debug::notification(notification, true);
    if (elapsedMs >= 0)
        detail += " elapsedMs=" + std::to_string(elapsedMs);
    PAPERBOX_LOG(debug, "Host <- Worker", detail);
#endif

    if (const auto* done = std::get_if<signal::OcrDoneEvent>(&notification.payload)) {
        emitEvent(*done);
        return true;
    }
    if (const auto* progress = std::get_if<signal::ExportProgressEvent>(&notification.payload)) {
        if (!m_export || m_export->jobId != progress->jobId) {
            PAPERBOX_LOG(debug, "paperbox::host", "ignoring stale export notification");
            return true;
        }
        if (progress->done()) {
            completeExport(progress->phase == ExportPhase::Succeeded, progress->error);
        } else if ((progress->phase == ExportPhase::CreatingPages || progress->phase == ExportPhase::Finalizing) &&
                   progress->total > 0 && progress->completed > 0 && progress->completed <= progress->total &&
                   (progress->phase == ExportPhase::Finalizing) == (progress->completed == progress->total)) {
            emitEvent(*progress);
        }
        return true;
    }
    if (auto* links = std::get_if<PageLinksNotification>(&notification.payload)) {
        if (links->generation != m_linkGeneration)
            return true;
        if (!links->generation || links->error.size() > ::paperbox::limit::MaxLinkStringBytes ||
            !std::all_of(links->pages.begin(), links->pages.end(), [](const ::paperbox::model::PageLinks& page) {
                return page.page >= 0 && ::paperbox::model::isValidLinks(page.links);
            })) {
            if (error)
                *error = "invalid page-link metadata";
            return false;
        }
        emitEvent(signal::PageLinksReadyEvent{documentEpoch(), std::move(links->pages), links->resourceLimited,
                                              std::move(links->error)});
        return true;
    }
    if (const auto* sign = std::get_if<SignInput>(&notification.payload))
        return handleSignInput(*sign, error, deadline);
    return true;
}

void WorkerSession::processIncomingNotifications()
{
    // Idle notifications are drained until the nonblocking channel has no
    // complete frame left; malformed or unexpected messages abort the session.
    if (m_inFlight || !m_ctrl.valid())
        return;

    std::string e;
    for (;;) {
        if (m_stopping && m_stopping->load()) {
            abort();
            break;
        }
        std::vector<std::byte> frame;
        const auto status = ::paperbox::internal::ipc::tryReadFrame(m_ctrl, &frame, &e);
        if (status == ::paperbox::internal::ipc::ReadStatus::NoData ||
            status == ::paperbox::internal::ipc::ReadStatus::Partial)
            break;
        if (status == ::paperbox::internal::ipc::ReadStatus::Closed) {
            PAPERBOX_LOG(warning, "paperbox::host", "worker control socket closed while idle");
            abort();
            break;
        }
        if (status == ::paperbox::internal::ipc::ReadStatus::Error) {
            PAPERBOX_LOG(warning, "paperbox::host", "worker control socket read error while idle: " + e);
            abort();
            break;
        }
        if (status == ::paperbox::internal::ipc::ReadStatus::Complete) {
            NotificationMessage notification;
            if (::paperbox::internal::ipc::zpp_codec::decode(frame, &notification, &e)) {
                if (!handleNotification(std::move(notification), &e)) {
                    PAPERBOX_LOG(warning, "paperbox::host",
                           "handling idle notification failed: " + e + "; aborting transport");
                    abort();
                    break;
                }
                continue;
            }
            PAPERBOX_LOG(critical, "paperbox::host",
                   "unexpected non-notification message while transport is idle; aborting transport");
            abort();
            break;
        }
    }
}

} // namespace paperbox::host
