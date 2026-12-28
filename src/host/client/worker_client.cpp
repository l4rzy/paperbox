// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/rendering/cancellation_state.hpp"
#include "host/runtime/process.hpp"
#include "host/transport/worker_connection.hpp"
#include "internal/logging/logging.hpp"
#include "internal/protocol/types.hpp"
#include <cstdlib>
#include <paperbox/client.hpp>
#include <string_view>

namespace paperbox {

using namespace host;

namespace {

std::unexpected<OperationError> unavailableWorker()
{
    return std::unexpected(OperationError { model::ErrorCode::Unavailable, "worker is unavailable" });
}

/// Applies PAPERBOX_SANDBOX=bwrap unless the caller supplied an explicit launcher.
Result<void> applySandboxEnvironment(LaunchOptions& options)
{
    if (!options.bubblewrap.empty())
        return { };
    const char* environment = std::getenv("PAPERBOX_SANDBOX");
    const std::string_view profile = environment ? environment : std::string_view { };
    if (profile.empty() || profile == "builtin")
        return { };
    if (profile != "bwrap") {
        PAPERBOX_LOG(
            warning, "paperbox::host", "Unknown PAPERBOX_SANDBOX value. Falling back to the built-in sandbox.");
        return { };
    }
    options.bubblewrap = WorkerProcess::findExecutable("bwrap");
    if (options.bubblewrap.empty())
        return std::unexpected(OperationError { model::ErrorCode::NotFound, "could not find the bwrap executable" });
    return { };
}

} // namespace

WorkerClient::WorkerClient()
    : m_connection(std::make_unique<host::WorkerConnection>(true))
{
}

WorkerClient::~WorkerClient() = default;

Result<void> WorkerClient::startSession(LaunchOptions options)
{
    if (const auto sandbox = applySandboxEnvironment(options); !sandbox)
        return sandbox;
    return m_connection->start(std::move(options));
}

void WorkerClient::stop()
{
    m_connection->stop();
}

State WorkerClient::state() const noexcept
{
    return m_connection->state();
}

std::uint64_t WorkerClient::restartCount() const noexcept
{
    return m_connection->restartCount();
}

std::uint64_t WorkerClient::documentEpoch() const noexcept
{
    return m_connection->documentEpoch();
}

::paperbox::model::SandboxStatus WorkerClient::sandboxStatus() const
{
    return m_connection->workerInfo().sandbox;
}

std::string WorkerClient::engineVersion() const
{
    return m_connection->workerInfo().engineVersion;
}

bool WorkerClient::usesSystemMuPdf() const
{
    return m_connection->workerInfo().systemMuPdf;
}

void WorkerClient::commitSessionReady()
{
    m_connection->commitSessionReady();
}

void WorkerClient::commitSessionFailed()
{
    m_connection->commitSessionFailed();
}

void WorkerClient::setEventWakeup(std::function<void()> wakeup)
{
    m_connection->setEventWakeup(std::move(wakeup));
}

std::deque<Event> WorkerClient::takeEvents()
{
    return m_connection->takeEvents();
}

bool WorkerClient::isConnected() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.isConnected(); });
}

std::optional<std::uint64_t> WorkerClient::workerMemoryBytes() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.workerMemoryBytes(); });
}

Result<OpenedDocument> WorkerClient::open(const std::filesystem::path& path, const OpenOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.open(path, options); }, unavailableWorker);
}

Result<OpenedDocument> WorkerClient::openData(std::span<const std::byte> data, const OpenOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.openData(data, options); },
                                unavailableWorker);
}

bool WorkerClient::close() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.close(); });
}

FileDescriptor WorkerClient::openSourceInput() const
{
    return m_connection->invoke([](WorkerSession& session) { return session.openSourceInput(); });
}

::paperbox::model::ResolvedLink WorkerClient::resolveLink(const std::string& uri) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.resolveLink(uri); });
}

Result<std::vector<model::TextBox>>
WorkerClient::extractPageText(int page, double dpiX, double dpiY, bool skipAnnots) const
{
    return m_connection->invoke(
        [&](WorkerSession& session) { return session.extractPageText(page, dpiX, dpiY, skipAnnots); },
        unavailableWorker);
}

Result<std::uint64_t> WorkerClient::submitOcrPage(int page, const std::string& language, int dpi) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.submitOcrPage(page, language, dpi); },
                                unavailableWorker);
}

Result<model::OcrResult> WorkerClient::takeOcrResult(std::uint64_t id) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.takeOcrResult(id); }, unavailableWorker);
}

bool WorkerClient::cancelOcrJobs() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.cancelOcrJobs(); });
}

std::vector<::paperbox::model::Font> WorkerClient::fonts(int page) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.fonts(page); });
}

std::optional<std::vector<::paperbox::model::EmbeddedFile>> WorkerClient::embeddedFiles() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.embeddedFiles(); });
}

std::optional<std::vector<::paperbox::model::OutlineNode>> WorkerClient::synopsis(bool allowHeuristic,
                                                                                  bool* generatedSynopsis) const
{
    if (generatedSynopsis)
        *generatedSynopsis = false;
    return m_connection->invoke(
        [&](WorkerSession& session) { return session.synopsis(allowHeuristic, generatedSynopsis); });
}

std::optional<::paperbox::model::LayersResponse> WorkerClient::layers() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.layers(); });
}

std::optional<::paperbox::model::LayersResponse>
WorkerClient::setLayer(const ::paperbox::model::SetLayerRequest& request) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.setLayer(request); });
}

::paperbox::model::DocumentMetadata WorkerClient::getDocumentInfo(const std::vector<std::string>& keys) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.getDocumentInfo(keys); });
}

std::optional<::paperbox::model::AnnotationHandle>
WorkerClient::addAnnotation(int page, const ::paperbox::model::Annotation& annotation) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.addAnnotation(page, annotation); });
}

bool WorkerClient::modifyAnnotation(int page,
                                    const std::string& handle,
                                    const ::paperbox::model::Annotation& annotation,
                                    bool appearance) const
{
    return m_connection->invoke(
        [&](WorkerSession& session) { return session.modifyAnnotation(page, handle, annotation, appearance); });
}

bool WorkerClient::removeAnnotation(int page, const std::string& handle) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.removeAnnotation(page, handle); });
}

Result<std::vector<model::OutputFormatInfo>> WorkerClient::queryOutputFormats() const
{
    return m_connection->invoke([](WorkerSession& session) { return session.queryOutputFormats(); }, unavailableWorker);
}

Result<void> WorkerClient::exportToFile(const std::filesystem::path& target, const model::ExportOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.exportToFile(target, options); },
                                unavailableWorker);
}

Result<std::uint64_t> WorkerClient::submitExport(const std::filesystem::path& target,
                                                 const model::ExportOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.submitExport(target, options); },
                                unavailableWorker);
}

::paperbox::model::SignResponse WorkerClient::signToFile(::paperbox::model::SignOptions request,
                                                         SigningProvider provider,
                                                         const std::filesystem::path& target) const
{
    return m_connection->invoke(
        [&](WorkerSession& session) {
            return session.signToFile({ { }, std::move(request) }, std::move(provider), target);
        },
        [] { return model::SignResponse { model::SigningResult::GenericError, "worker is unavailable" }; });
}

std::optional<::paperbox::model::FormUpdateResponse>
WorkerClient::updateForm(const ::paperbox::model::FormUpdateRequest& request) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.updateForm(request); });
}

std::optional<::paperbox::model::FormUpdateResponse>
WorkerClient::resetForm(const ::paperbox::model::FormResetRequest& request) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.resetForm(request); });
}

std::optional<::paperbox::model::FormUpdateResponse>
WorkerClient::clickFormButton(const ::paperbox::model::FormButtonClickRequest& request) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.clickFormButton(request); });
}

Result<void> WorkerClient::applySettings(const model::DocumentSettings& settings) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.applySettings(settings); },
                                unavailableWorker);
}

RenderJob WorkerClient::renderAsync(const PageRenderRequest& request) const
{
    auto state = std::make_shared<host::detail::CancellationState>();
    auto result = m_connection->enqueue(
        [request, state](WorkerSession& session) -> Result<RenderedPage> {
            {
                const std::lock_guard lock(state->mutex);
                if (state->requested)
                    return std::unexpected(OperationError { model::ErrorCode::Cancelled, "render cancelled" });
            }
            return session.renderPage(request, state->descriptor.get());
        },
        unavailableWorker,
        [state] {
            const std::lock_guard lock(state->mutex);
            state->ready.notify_all();
        });
    return RenderJob(std::move(state), std::move(result));
}

} // namespace paperbox
