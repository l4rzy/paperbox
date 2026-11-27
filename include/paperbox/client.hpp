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
#include <paperbox/signing_provider.hpp>
#include <span>
#include <string>
#include <vector>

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
    std::filesystem::path cacheRoot; // empty disables persistence
    /// An explicit Bubblewrap executable enables the Bubblewrap sandbox profile.
    std::filesystem::path bubblewrap;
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
    bool start(LaunchOptions options);

    /// Stops the worker, disables automatic recovery, and clears queued events.
    void stop();

    /// Tests whether the transport is connected, including during session recovery.
    bool isConnected() const;
    /// Resident worker memory in bytes, when the process status is readable.
    std::optional<std::uint64_t> workerMemoryBytes() const;

    State state() const noexcept;

    /// Number of successful automatic restarts during this client's lifetime.
    std::uint64_t restartCount() const noexcept;

    /// Compare with paperbox::signal::PageLinksReadyEvent::epoch before applying queued links.
    std::uint64_t documentEpoch() const noexcept;

    /// Sandbox facts reported by the current worker's handshake.
    ::paperbox::model::SandboxStatus sandboxStatus() const;

    std::string engineVersion() const;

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

    /// On success, replaces the optional pages output with zero-based page snapshots.
    /// Retry with a password when the result is NeedsPassword.
    ::paperbox::model::OpenStatus
    open(const std::filesystem::path& path, const std::string& password,
         std::vector<::paperbox::model::PageInfo>* pages,
         ::paperbox::model::DocumentType type = ::paperbox::model::DocumentType::Pdf) const;
    /// Opens bytes with the same result contract as open(). The input span is borrowed for the call.
    ::paperbox::model::OpenStatus
    openData(std::span<const std::byte> data, const std::string& password,
             std::vector<::paperbox::model::PageInfo>* pages,
             ::paperbox::model::DocumentType type = ::paperbox::model::DocumentType::Pdf) const;
    /// Closes the document and discards any pending background export output.
    bool close() const;
    /// Queues a render for a zero-based page. Width and height specify the full page in pixels.
    /// A tile crops that pixel canvas. Optional links use normalized page coordinates.
    RenderJob renderAsync(int page, int width, int height, std::optional<::paperbox::model::RenderTile> tile = {},
                          bool includeLinks = false) const;
    ::paperbox::model::ResolvedLink resolveLink(const std::string& uri) const;
    /// Returns device-pixel text bounds at the given DPI. Use success to distinguish an empty page from failure.
    std::vector<::paperbox::model::TextBox> getTextBoxesForPage(int page, double dpiX, double dpiY,
                                                                bool skipAnnots = false, bool* success = nullptr) const;
    /// Queues OCR on the retained source and returns the job ID if accepted.
    std::optional<std::uint64_t> startOcrPage(int page, const std::string& language, int dpi) const;
    /// Consumes the completed result for an ID received in paperbox::signal::OcrDoneEvent.
    ::paperbox::model::OcrResult ocrResult(std::uint64_t id) const;
    bool cancelOcrJobs() const;
    /// A negative page index requests fonts across the document.
    std::vector<::paperbox::model::Font> fonts(int page) const;
    /// An empty vector is a successful attachment query. Failure returns std::nullopt.
    std::optional<std::vector<::paperbox::model::EmbeddedFile>> embeddedFiles() const;
    /// Uses a generated PDF outline as a fallback when allowHeuristic is true.
    std::optional<std::vector<::paperbox::model::OutlineNode>> synopsis(bool allowHeuristic = true,
                                                                        bool* generatedSynopsis = nullptr) const;
    std::optional<::paperbox::model::LayersResponse> layers() const;
    /// Applies a selection and returns the updated layer tree, including related selection changes.
    std::optional<::paperbox::model::LayersResponse> setLayer(const ::paperbox::model::SetLayerRequest& request) const;
    /// An empty key list requests all available metadata.
    ::paperbox::model::DocumentMetadata getDocumentInfo(const std::vector<std::string>& keys = {}) const;
    std::optional<::paperbox::model::AnnotationHandle>
    addAnnotation(int page, const ::paperbox::model::Annotation& annotation) const;
    bool modifyAnnotation(int page, const std::string& handle, const ::paperbox::model::Annotation& annotation,
                          bool appearance) const;
    bool removeAnnotation(int page, const std::string& handle) const;
    /// Queries the export profiles advertised for the current document.
    std::optional<std::vector<::paperbox::model::OutputFormatInfo>> outputFormats() const;
    /// Runs the export synchronously and publishes the destination only on success.
    bool exportDocument(const std::filesystem::path& target, const ::paperbox::model::ExportOptions& options) const;
    /// Starts an original-source export and returns the ID used by paperbox::signal::ExportProgressEvent.
    /// One background export can be pending at a time.
    std::optional<std::uint64_t> startExport(const std::filesystem::path& target,
                                             const ::paperbox::model::ExportOptions& options) const;
    /// Runs the signing exchange and publishes the signed copy only on success.
    ::paperbox::model::SignResponse signToFile(::paperbox::model::SignOptions request, SigningProvider provider,
                                               const std::filesystem::path& target) const;
    std::optional<::paperbox::model::FormUpdateResponse>
    updateForm(const ::paperbox::model::FormUpdateRequest& request) const;
    std::optional<::paperbox::model::FormUpdateResponse>
    resetForm(const ::paperbox::model::FormResetRequest& request) const;
    std::optional<::paperbox::model::FormUpdateResponse>
    clickFormButton(const ::paperbox::model::FormButtonClickRequest& request) const;
    /// Applies settings to the connected worker, including to documents opened later in that session.
    bool setSettings(const ::paperbox::model::DocumentSettings& settings) const;

  private:
    friend class nss::SourceAccess;
    FileDescriptor openSourceInput() const;
    std::unique_ptr<host::WorkerConnection> m_connection;
};

} // namespace paperbox
#endif
