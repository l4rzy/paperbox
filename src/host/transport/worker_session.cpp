// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_session.hpp"
#include "host/caching/pdf_toc_cache.hpp"
#include "host/runtime/process_memory.hpp"
#include "host/transport/request_timeout.hpp"
#include "internal/logging/logging.hpp"
#include "internal/model/validation_helpers.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/limits.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/validation.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace paperbox::host {

using namespace paperbox::model;
using namespace ::paperbox::internal::protocol;
namespace timeout = ::paperbox::internal::ipc::timeout;

WorkerSession::WorkerSession(EventSink events, std::function<void()> wakeup, const std::atomic<bool>* stopping)
    : m_events(std::move(events))
    , m_wakeup(std::move(wakeup))
    , m_stopping(stopping)
{
}

WorkerSession::~WorkerSession()
{
    stop();
}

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

Result<PingResponse> WorkerSession::start(const LaunchOptions& options)
{
    stop();
    m_cacheRoot = options.cacheRoot;
    const auto stopped = [&] {
        return m_stopping && m_stopping->load();
    };
    const auto fail = [&](OperationError failure) {
        if (stopped())
            failure = { ErrorCode::Cancelled, "worker startup was interrupted" };
        cleanupSession();
        return std::unexpected(std::move(failure));
    };
    auto binary = WorkerProcess::findBinary(options.binary);
    if (binary.empty() || stopped()) {
        if (options.binary.empty())
            return fail({ ErrorCode::NotFound, "could not find the paperbox-worker executable" });
        return fail({ ErrorCode::InvalidRequest, "worker path is not executable: " + options.binary.string() });
    }
    if (!options.bubblewrap.empty()) {
        std::error_code error;
        binary = std::filesystem::canonical(binary, error);
        if (error)
            return fail({ ErrorCode::Io, "could not resolve worker path: " + error.message() });
    }
    auto root = temporaryDirectory();
    if (root.empty())
        return fail({ ErrorCode::Io, "could not access the Paperbox temporary directory" });
    auto pattern = (root / ("worker-" + std::to_string(::getpid()) + "-XXXXXX")).string();
    const char* directory = ::mkdtemp(pattern.data());
    if (!directory) {
        const std::error_code error(errno, std::generic_category());
        return fail({ ErrorCode::Io, "could not create worker session directory: " + error.message() });
    }
    m_sessionDirectory = directory;
    const auto control = m_sessionDirectory / "ctrl.sock";
    const auto descriptors = m_sessionDirectory / "fd.sock";
    std::string error;
    if (!m_fd.listen(descriptors.string(), &error))
        return fail({ ErrorCode::Io, "could not listen on worker descriptor socket: " + error });
    std::vector<std::string> arguments { "--socket", control.string(), "--fd-socket", descriptors.string() };
    std::vector<std::filesystem::path> tessDataDirectories;
    for (const auto& path : options.tessDataDirectories) {
        if (path.empty())
            continue;
        if (options.bubblewrap.empty()) {
            arguments.insert(arguments.end(), { "--tessdata-dir", path.string() });
        } else {
            std::error_code ec;
            const auto absolute = std::filesystem::absolute(path, ec).lexically_normal();
            if (ec)
                return fail({ ErrorCode::Io, "could not resolve OCR data directory: " + ec.message() });
            tessDataDirectories.push_back(absolute);
            arguments.insert(arguments.end(), { "--tessdata-dir", absolute.string() });
        }
    }
    if (stopped())
        return fail({ ErrorCode::Cancelled, "worker startup was interrupted" });
    if (options.bubblewrap.empty()) {
        if (m_process.start(binary, arguments, &error))
            m_workerPid = m_process.pid();
    } else {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        m_workerPid = m_process.startBubblewrap(options.bubblewrap,
                                                binary,
                                                std::move(arguments),
                                                m_sessionDirectory,
                                                tessDataDirectories,
                                                deadline,
                                                &error);
    }
    if (m_workerPid <= 0) {
        auto message = "could not launch worker " + binary.string() + ": " + error;
        PAPERBOX_LOG(warning, "paperbox::host", message);
        return fail({ ErrorCode::Unavailable, std::move(message) });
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
        return fail({ ErrorCode::Unavailable, "worker did not connect to the descriptor socket" });
    if (!publishInterrupts())
        return fail({ ErrorCode::Io, "could not duplicate worker sockets" });
    const auto controlDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!stopped() && std::chrono::steady_clock::now() < controlDeadline && !m_process.takeExit()) {
        if (m_ctrl.connect(control.string(), m_workerPid, &error, 25))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!m_ctrl.valid() || stopped())
        return fail({ ErrorCode::Unavailable, "could not connect to the worker control socket" });
    if (!publishInterrupts())
        return fail({ ErrorCode::Io, "could not duplicate worker sockets" });
    auto info = takeResponse<PingResponse>(call(PingRequest { std::string(::paperbox::internal::ipc::COMPAT) }),
                                           "worker handshake");
    if (!info)
        return fail(std::move(info.error()));
    if (stopped())
        return fail({ ErrorCode::Cancelled, "worker startup was interrupted" });
    if (info->compat != ::paperbox::internal::ipc::COMPAT || info->pid != m_workerPid)
        return fail({ ErrorCode::Unavailable, "worker handshake reported an incompatible protocol or process" });
    if (!options.bubblewrap.empty() && info->sandbox.profile != "paperbox.linux.bwrap.v1")
        return fail({ ErrorCode::Unavailable, "worker did not report the requested Bubblewrap profile" });
    m_intentionalStop = false;
    m_frames.start(m_frameSession, m_wakeup);
    return info;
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
            emitEvent(signal::WorkerDiedEvent { *code });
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
    const auto response = call(ReleaseFrameSlotRequest { slotId, leaseId });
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
    m_signingAuthorization = { };
    m_signingProvider = { };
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
        emitEvent(signal::WorkerDiedEvent { -1 });
}

bool WorkerSession::isConnected() const
{
    return m_ctrl.valid() && m_process.pid() > 0;
}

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
        return { };
    const auto layoutKey = caching::epub::Cache::layoutKey(m_settings);
    if (m_epubCachePath && m_epubCacheLayoutKey && *m_epubCacheLayoutKey == layoutKey)
        return *m_epubCachePath;

    const auto cachePath = caching::epub::Cache::cacheFilePath(m_cacheRoot, source.path(), m_settings);
    if (cachePath.empty())
        return { };

    m_epubCachePath = cachePath;
    m_epubCacheLayoutKey = layoutKey;
    return cachePath;
}

Result<OpenedDocument> WorkerSession::open(const std::filesystem::path& path, const OpenOptions& options)
{
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker is unavailable" });
    std::string error;
    auto source = InputFile::open(path, &error);
    if (!source)
        return std::unexpected(OperationError { ErrorCode::Io, "could not open document: " + error });
    return openInput(std::move(*source), options, true);
}

Result<OpenedDocument>
WorkerSession::openInput(InputFile source, const OpenOptions& options, bool useEpubAcceleratorCache)
{
#ifdef PAPERBOX_DEBUG_ENABLED
    const auto pageLinksStartedAt = std::chrono::steady_clock::now();
#endif
    const bool cacheEpub = useEpubAcceleratorCache && options.type == DocumentType::Epub;
    const auto cachePath = cacheEpub ? caching::epub::Cache::cacheFilePath(m_cacheRoot, source.path(), m_settings)
                                     : std::filesystem::path { };
    std::vector<std::uint8_t> accelerator;
    if (auto cached = caching::epub::Cache::loadAt(cachePath); cached && cached->accelerator)
        accelerator = std::move(*cached->accelerator);
    OpenRequest req {
        { m_nextTransfer++ }, source.path().filename().string(), options.password, options.type, accelerator
    };
    std::string error;
    if (!m_fd.send(req.file.transferId, source.descriptor(), &error))
        return std::unexpected(
            OperationError { ErrorCode::Unavailable, "could not send document to worker: " + error });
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
    auto opened = takeResponse<OpenResponse>(call(std::move(req)), "open");
    if (!opened) {
        if (opened.error().code == ErrorCode::PermissionDenied)
            opened.error().code = ErrorCode::PasswordRequired;
        PAPERBOX_LOG(warning, "paperbox::host", "open failed: " + opened.error().message);
        return std::unexpected(std::move(opened.error()));
    }
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker disconnected while opening document" });
    m_frames.clearMappings();
    if (!cachePath.empty()) {
        m_epubCachePath = cachePath;
        m_epubCacheLayoutKey = caching::epub::Cache::layoutKey(m_settings);
        if (!opened->epubAccelerator.empty() && opened->epubAccelerator != accelerator)
            (void)caching::epub::Cache::saveAcceleratorAt(cachePath, opened->epubAccelerator);
    }
    if (options.type == DocumentType::Pdf)
        m_pdfPageCount = static_cast<int>(opened->pages.size());
    m_sourceFile = std::move(source);
    m_useEpubCache = cacheEpub;
    return OpenedDocument { std::move(opened->pages), documentEpoch() };
}

Result<OpenedDocument> WorkerSession::openData(std::span<const std::byte> data, const OpenOptions& options)
{
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker is unavailable" });
    std::string error;
    auto source = InputFile::stage(data, m_sessionDirectory, &error);
    if (!source)
        return std::unexpected(OperationError { ErrorCode::Io, "could not stage document data: " + error });
    return openInput(std::move(*source), options, false);
}

FileDescriptor WorkerSession::openSourceInput() const
{
    return m_sourceFile ? m_sourceFile->openReader() : FileDescriptor { };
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
    auto response = call(CloseRequest { });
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
    auto response = call(::paperbox::internal::protocol::ResolveLinkRequest { uri, m_linkGeneration });
    if (response && !response->error)
        if (const auto* resolved = std::get_if<::paperbox::internal::protocol::ResolveLinkResponse>(&response->payload))
            return resolved->target;
    return { };
}

Result<RenderedPage> WorkerSession::renderPage(const PageRenderRequest& page, int cancellationFd)
{
    const auto epoch = documentEpoch();
    if (page.documentEpoch && *page.documentEpoch != epoch)
        return std::unexpected(
            OperationError { ErrorCode::StaleDocument, "render request refers to a previous document" });

    // Validate before sending the cookie so the worker can claim its descriptor.
    RenderRequest request { page.page, page.width, page.height, page.tile };
    request.includeLinks = page.includeLinks;
    request.generation = m_linkGeneration;
    std::string_view reason;
    if (!isValidRenderRequest(request, &reason))
        return std::unexpected(OperationError { ErrorCode::InvalidRequest, std::string(reason) });
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker is unavailable" });

    if (cancellationFd >= 0) {
        request.cancelTransferId = m_nextTransfer++;
        std::string error;
        if (!m_fd.send(request.cancelTransferId, cancellationFd, &error)) {
            return std::unexpected(
                OperationError { ErrorCode::Unavailable, "could not send render cancellation cookie: " + error });
        }
    }

    const auto id = m_nextId;
    auto render = takeResponse<RenderResponse>(call(request), "render");
    if (!render)
        return std::unexpected(std::move(render.error()));

    std::string error;
    const int descriptor = render->frame.transferId ? m_fd.receive(render->frame.transferId, &error) : -1;
    auto frame = m_frames.acquire(render->frame, id, descriptor, &error);
    if (!frame)
        return std::unexpected(OperationError { ErrorCode::Internal, "could not acquire render frame: " + error });

    RenderLinks links;
    if (page.includeLinks && render->links && render->links->generation == m_linkGeneration) {
        if (::paperbox::model::isValidRenderLinks(*render->links))
            links = std::move(*render->links);
        else
            links = { m_linkGeneration, { }, "invalid render link metadata" };
    }
    return RenderedPage { std::move(frame), std::move(links), epoch };
}

Result<std::vector<TextBox>> WorkerSession::extractPageText(int page, double dpiX, double dpiY, bool skipAnnots)
{
    auto text =
        takeResponse<TextBoxesResponse>(call(TextBoxesRequest { page, dpiX, dpiY, skipAnnots }), "text extraction");
    if (!text)
        return std::unexpected(std::move(text.error()));
    return std::move(text->boxes);
}

// =============================================================================
// OCR Input Transfer & Job Control
// =============================================================================

Result<std::uint64_t> WorkerSession::submitOcrPage(int page, const std::string& language, int dpi)
{
    // The worker validates the request before claiming the descriptor.
    OcrPageRequest request { { m_nextTransfer }, page, dpi, language };
    std::string_view reason;
    if (!isValidOcrPageRequest(request, &reason))
        return std::unexpected(OperationError { ErrorCode::InvalidRequest, std::string(reason) });
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker is unavailable" });
    if (!m_sourceFile)
        return std::unexpected(OperationError { ErrorCode::NotOpen, "no document is open" });

    std::string error;
    auto input = m_sourceFile->openReader(&error);
    if (!input)
        return std::unexpected(OperationError { ErrorCode::Io, "could not reopen document for OCR: " + error });
    const auto transfer = m_nextTransfer++;
    if (!m_fd.send(transfer, input.get(), &error))
        return std::unexpected(OperationError { ErrorCode::Unavailable, "could not send OCR source: " + error });
    request.file.transferId = transfer;
    auto job = takeResponse<JobResponse>(call(std::move(request)), "OCR submission");
    if (!job)
        return std::unexpected(std::move(job.error()));
    return job->jobId;
}

Result<OcrResult> WorkerSession::takeOcrResult(std::uint64_t id)
{
    auto result = takeResponse<OcrResponse>(call(OcrResultRequest { id }), "OCR result");
    if (!result)
        return std::unexpected(std::move(result.error()));
    return std::move(result->result);
}

bool WorkerSession::cancelOcrJobs()
{
    const auto response = call(CancelOcrJobsRequest { });
    return response && !response->error;
}

// =============================================================================
// Document Inspection & Layers
// =============================================================================

std::vector<Font> WorkerSession::fonts(int page)
{
    auto response = call(FontsRequest { page });
    if (!response || response->error)
        return { };
    if (auto* value = std::get_if<FontsResponse>(&response->payload))
        return std::move(value->fonts);
    return { };
}

std::optional<std::vector<EmbeddedFile>> WorkerSession::embeddedFiles()
{
    auto response = call(EmbeddedFilesRequest { }, /*reportFailure=*/true);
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
    auto response = call(SynopsisRequest { }, /*reportFailure=*/true);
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
                return std::vector<OutlineNode> { };
            const auto cachePath = caching::pdf::tocCachePath(m_cacheRoot, m_sourceFile->descriptor());
            if (auto cached = caching::pdf::loadToc(cachePath, m_pdfPageCount)) {
                m_pdfSynopsis = std::move(*cached);
                m_pdfSynopsisGenerated = true;
                if (generatedSynopsis)
                    *generatedSynopsis = true;
                return *m_pdfSynopsis;
            }
            auto generated = call(SynopsisRequest { true }, /*reportFailure=*/true);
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

std::optional<LayersResponse> WorkerSession::layers()
{
    return requestLayers(LayersRequest { });
}

std::optional<LayersResponse> WorkerSession::setLayer(const SetLayerRequest& request)
{
    return requestLayers(request);
}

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
    auto response = call(MetadataRequest { keys });
    if (!response || response->error)
        return { };
    if (auto* value = std::get_if<MetadataResponse>(&response->payload))
        return std::move(value->metadata);
    return { };
}

// =============================================================================
// Annotation Mutations
// =============================================================================

std::optional<AnnotationHandle> WorkerSession::addAnnotation(int page, const Annotation& annotation)
{
    auto response = call(AnnotationAddRequest { page, annotation }, true);
    if (!response || response->error)
        return std::nullopt;
    if (auto* value = std::get_if<AnnotationResponse>(&response->payload))
        return value->handle;
    return std::nullopt;
}

bool WorkerSession::modifyAnnotation(int page, const std::string& handle, const Annotation& annotation, bool appearance)
{
    auto response = call(AnnotationModifyRequest { { page, { handle }, annotation, appearance } }, true);
    return response && !response->error;
}

bool WorkerSession::removeAnnotation(int page, const std::string& handle)
{
    auto response = call(AnnotationRemoveRequest { page, { handle } }, true);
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

Result<void> WorkerSession::applySettings(const DocumentSettings& settings)
{
    std::string_view reason;
    if (!isValidDocumentSettings(settings, &reason))
        return std::unexpected(OperationError { ErrorCode::InvalidRequest, std::string(reason) });
    auto response = takeResponse<std::monostate>(call(SettingsRequest { settings }), "apply settings");
    if (!response)
        return std::unexpected(std::move(response.error()));
    m_settings = settings;
    return { };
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
        return { };

    if (m_inFlight) {
        PAPERBOX_LOG(critical, "paperbox::host", "concurrent or reentrant RPC call detected; aborting transport");
        abort();
        return { };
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
                transport->m_signingAuthorization = { };
                transport->m_signingProvider = { };
                transport->m_inFlight = false;
            }
        } guard { this };

        // Phase 3: build and write the request. The id comes from the monotonic
        // counter used to correlate the upcoming response; the write itself is
        // bounded by the control-write timeout.
        if (std::holds_alternative<OpenRequest>(payload))
            ++m_documentEpoch;
        const auto id = m_nextId++;
        RequestMessage request { id, std::move(payload) };
        if (const auto* sign = std::get_if<SignRequest>(&request.payload))
            m_signingAuthorization = { id, sign->options.certificateNickname };
        PAPERBOX_LOG(debug, "Host -> Worker", ::paperbox::internal::ipc::debug::request(request, true));
        std::string error;
        if (!::paperbox::internal::ipc::zpp_codec::writeMessage(
                m_ctrl, request, timeout::ControlWriteMs, &error, "host")) {
            PAPERBOX_LOG(warning, "paperbox::host", "request write failed: " + error + "; aborting transport");
            abort();
            return { };
        }

        // Phase 4: receive the matching response, then publish it before the guard
        // restores idle dispatch. Buffered notifications are drained afterward.
        const auto started = std::chrono::steady_clock::now();
        const auto deadline = started + std::chrono::milliseconds(requestTimeoutFor(request.payload));
        response = receiveResponse(id, deadline);
        if (!response)
            return { };
        if (reportFailure && response->error && response->error->code != ErrorCode::Cancelled)
            emitEvent(signal::OperationFailedEvent { response->error->message, response->error->code });
        if (!response->error && std::holds_alternative<OpenRequest>(request.payload)) {
            // Publish the generation before draining queued link notifications.
            if (const auto* opened = std::get_if<OpenResponse>(&response->payload))
                m_linkGeneration = opened->linkGeneration;
        }
#ifdef PAPERBOX_DEBUG_ENABLED
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        PAPERBOX_LOG(debug,
                     "Host <- Worker",
                     ::paperbox::internal::ipc::debug::response(*response, true)
                         + " elapsedMs=" + std::to_string(elapsed));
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
        return { };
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
            return abortWith("protocol stream desynchronization: expected response id=" + std::to_string(requestId)
                                 + " but received id=" + std::to_string(response.id),
                             true);
        }

        NotificationMessage notification;
        if (!::paperbox::internal::ipc::zpp_codec::decode(frame, &notification, &error))
            return abortWith("protocol message decode failed: " + error, true);

        if (!handleNotification(std::move(notification), &error, deadline))
            return abortWith(error);
    }
}

bool WorkerSession::handleNotification(NotificationMessage notification,
                                       std::string* error,
                                       std::chrono::steady_clock::time_point deadline)
{
    // Notifications are worker-to-host events. Signing input is the only
    // notification that requires a reply on the same control channel.
#ifdef PAPERBOX_DEBUG_ENABLED
    std::int64_t elapsedMs = -1;
    if (const auto* links = std::get_if<PageLinksNotification>(&notification.payload);
        links && links->generation == m_linkGeneration && m_pageLinksStartedAt) {
        elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()
                                                                          - *m_pageLinksStartedAt)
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
        } else if ((progress->phase == ExportPhase::CreatingPages || progress->phase == ExportPhase::Finalizing)
                   && progress->total > 0 && progress->completed > 0 && progress->completed <= progress->total
                   && (progress->phase == ExportPhase::Finalizing) == (progress->completed == progress->total)) {
            emitEvent(*progress);
        }
        return true;
    }
    if (auto* links = std::get_if<PageLinksNotification>(&notification.payload)) {
        if (links->generation != m_linkGeneration)
            return true;
        if (!links->generation || links->error.size() > ::paperbox::limit::MaxLinkStringBytes
            || !std::all_of(links->pages.begin(), links->pages.end(), [](const ::paperbox::model::PageLinks& page) {
                   return page.page >= 0 && ::paperbox::model::isValidLinks(page.links);
               })) {
            if (error)
                *error = "invalid page-link metadata";
            return false;
        }
        emitEvent(signal::PageLinksReadyEvent {
            documentEpoch(), std::move(links->pages), links->resourceLimited, std::move(links->error) });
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
        if (status == ::paperbox::internal::ipc::ReadStatus::NoData
            || status == ::paperbox::internal::ipc::ReadStatus::Partial)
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
                    PAPERBOX_LOG(
                        warning, "paperbox::host", "handling idle notification failed: " + e + "; aborting transport");
                    abort();
                    break;
                }
                continue;
            }
            PAPERBOX_LOG(critical,
                         "paperbox::host",
                         "unexpected non-notification message while transport is idle; aborting transport");
            abort();
            break;
        }
    }
}

} // namespace paperbox::host
