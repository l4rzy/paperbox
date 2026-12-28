// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_CLIENT_HPP
#define PAPERBOX_CLIENT_HPP
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <paperbox/event.hpp>
#include <paperbox/file_descriptor.hpp>
#include <paperbox/model/export.hpp>
#include <paperbox/model/sandbox_status.hpp>
#include <paperbox/model/types.hpp>
#include <paperbox/render_job.hpp>
#include <paperbox/result.hpp>
#include <paperbox/signing_provider.hpp>
#include <span>
#include <string>
#include <vector>

/// Public client, model, event, and helper types for document readers.
namespace paperbox {

namespace host {

class WorkerConnection;

}

namespace nss {

class SourceAccess;

}
/// Consumer-facing readiness. A replacement worker stays Recovering until the caller confirms recovery.
enum class State { Stopped, Ready, Recovering, Failed };

/// Worker executable, resource directories, and launch-time sandbox options.
struct LaunchOptions {
    /// An empty path searches the configured build and install locations, then PATH.
    std::filesystem::path binary;
    /// Additional directories containing Tesseract language data.
    std::vector<std::filesystem::path> tessDataDirectories;
    /// Root for persistent worker caches; empty disables persistence.
    std::filesystem::path cacheRoot;
    /// An explicit Bubblewrap executable enables the Bubblewrap sandbox profile.
    std::filesystem::path bubblewrap;
};

/// Document format and optional password used when opening a document.
struct OpenOptions {
    /// Format of the input document.
    model::DocumentType type = model::DocumentType::Pdf;
    /// Password for encrypted input; empty when no password is required.
    std::string password = { };
};

/// Initial page snapshots returned by open() or openData().
struct OpenedDocument {
    /// Page snapshots in document order.
    std::vector<model::PageInfo> pages;
    /// Identifies these page snapshots within the client that opened the document.
    std::uint64_t documentEpoch = 0;
};

/// Thread-safe client for one worker session and one open document at a time.
/// During recovery, callers can reopen the document, restore settings, inspect
/// the result, and confirm readiness. The caller owns the recovery policy.
/// Stop calling methods before destruction. Providers and wakeups must avoid
/// reentering the client. Replacing a wakeup waits for an active invocation.
class WorkerClient final {
public:
    WorkerClient();

    ~WorkerClient();

    /// Starts a fresh session and waits for the worker handshake.
    [[nodiscard]] Result<void> startSession(LaunchOptions options = { });

    /// Stops the worker, disables automatic recovery, and clears queued events.
    void stop();

    /// Tests whether the transport is connected, including during session recovery.
    bool isConnected() const;
    /// Resident worker memory in bytes, when the process status is readable.
    std::optional<std::uint64_t> workerMemoryBytes() const;

    /// Current worker-session lifecycle state.
    State state() const noexcept;

    /// Number of successful automatic restarts during this client's lifetime.
    std::uint64_t restartCount() const noexcept;

    /// Compare with paperbox::signal::PageLinksReadyEvent::epoch before applying queued links.
    std::uint64_t documentEpoch() const noexcept;

    /// Sandbox facts reported by the current worker's handshake.
    ::paperbox::model::SandboxStatus sandboxStatus() const;

    /// Document-engine version reported by the connected worker.
    std::string engineVersion() const;

    /// Whether the worker uses a system MuPDF build instead of the bundled build.
    bool usesSystemMuPdf() const;

    /// Marks recovery complete after the caller has restored the document state.
    void commitSessionReady();

    /// Marks recovery as failed when the caller cannot restore the document state.
    void commitSessionFailed();

    /// Registers a short wakeup on the I/O thread when events become available.
    /// Post work back to the consumer thread and call takeEvents there. An empty callback clears it.
    void setEventWakeup(std::function<void()> wakeup);

    /// Removes and returns all queued events in delivery order.
    std::deque<Event> takeEvents();

    /// Returns the initial page snapshots and their epoch. Retry with a password on PasswordRequired.
    [[nodiscard]] Result<OpenedDocument> open(const std::filesystem::path& path,
                                              const OpenOptions& options = { }) const;
    /// Borrows bytes for the duration of the call.
    [[nodiscard]] Result<OpenedDocument> openData(std::span<const std::byte> data,
                                                  const OpenOptions& options = { }) const;

    /// Closes the document and discards any pending background export output.
    bool close() const;
    /// Submit a render and use RenderJob::takeResult() for the frame, epoch, or error.
    [[nodiscard]] RenderJob renderAsync(const PageRenderRequest& request) const;
    /// Resolves an external URI or an internal destination from the active document.
    ::paperbox::model::ResolvedLink resolveLink(const std::string& uri) const;
    /// Returns UTF-8 text boxes in device pixels at the requested DPI.
    [[nodiscard]] Result<std::vector<model::TextBox>>
    extractPageText(int page, double dpiX, double dpiY, bool skipAnnots = false) const;
    /// Queues OCR on the retained source and returns the job ID if accepted.
    [[nodiscard]] Result<std::uint64_t> submitOcrPage(int page, const std::string& language, int dpi) const;
    /// Consumes a completed job reported by OcrDoneEvent. OcrStatus describes the recognition outcome.
    [[nodiscard]] Result<model::OcrResult> takeOcrResult(std::uint64_t id) const;
    /// Cancels queued and active OCR jobs; returns true when the request was accepted.
    bool cancelOcrJobs() const;
    /// A negative page index requests fonts across the document.
    std::vector<::paperbox::model::Font> fonts(int page) const;
    /// An empty vector is a successful attachment query. Failure returns std::nullopt.
    std::optional<std::vector<::paperbox::model::EmbeddedFile>> embeddedFiles() const;
    /// Uses a generated PDF outline as a fallback when allowHeuristic is true.
    std::optional<std::vector<::paperbox::model::OutlineNode>> synopsis(bool allowHeuristic = true,
                                                                        bool* generatedSynopsis = nullptr) const;
    /// Returns the PDF optional-content tree, or std::nullopt when it is unavailable.
    std::optional<::paperbox::model::LayersResponse> layers() const;
    /// Applies a selection and returns the updated layer tree, including related selection changes.
    std::optional<::paperbox::model::LayersResponse> setLayer(const ::paperbox::model::SetLayerRequest& request) const;
    /// An empty key list requests all available metadata.
    ::paperbox::model::DocumentMetadata getDocumentInfo(const std::vector<std::string>& keys = { }) const;
    /// Adds an editable annotation and returns its session-local handle, or std::nullopt on failure.
    std::optional<::paperbox::model::AnnotationHandle>
    addAnnotation(int page, const ::paperbox::model::Annotation& annotation) const;
    /// Replaces an annotation by handle; appearance=true requests an appearance update.
    bool modifyAnnotation(int page,
                          const std::string& handle,
                          const ::paperbox::model::Annotation& annotation,
                          bool appearance) const;
    /// Removes an annotation by handle; returns true when the document accepted the removal.
    bool removeAnnotation(int page, const std::string& handle) const;
    /// Queries the export profiles advertised for the current document.
    [[nodiscard]] Result<std::vector<model::OutputFormatInfo>> queryOutputFormats() const;
    /// Runs the export synchronously and publishes the destination only on success.
    [[nodiscard]] Result<void> exportToFile(const std::filesystem::path& target,
                                            const model::ExportOptions& options) const;
    /// Starts an original-source export and returns the ID used by paperbox::signal::ExportProgressEvent.
    /// One background export can be pending at a time.
    [[nodiscard]] Result<std::uint64_t> submitExport(const std::filesystem::path& target,
                                                     const model::ExportOptions& options) const;
    /// Runs the signing exchange and publishes the signed copy only on success.
    ::paperbox::model::SignResponse signToFile(::paperbox::model::SignOptions request,
                                               SigningProvider provider,
                                               const std::filesystem::path& target) const;
    /// Updates a form field and returns affected fields and pages, or std::nullopt on failure.
    std::optional<::paperbox::model::FormUpdateResponse>
    updateForm(const ::paperbox::model::FormUpdateRequest& request) const;
    /// Resets a form field and returns affected fields and pages, or std::nullopt on failure.
    std::optional<::paperbox::model::FormUpdateResponse>
    resetForm(const ::paperbox::model::FormResetRequest& request) const;
    /// Activates a JavaScript push button and returns affected fields and pages, or std::nullopt on failure.
    std::optional<::paperbox::model::FormUpdateResponse>
    clickFormButton(const ::paperbox::model::FormButtonClickRequest& request) const;
    /// Applies settings to the connected worker, including to documents opened later in that session.
    [[nodiscard]] Result<void> applySettings(const model::DocumentSettings& settings) const;

private:
    friend class nss::SourceAccess;
    FileDescriptor openSourceInput() const;
    std::unique_ptr<host::WorkerConnection> m_connection;
};

} // namespace paperbox
#endif
