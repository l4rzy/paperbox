// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/rendering/cancellation_state.hpp"
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include <paperbox/client.hpp>

namespace paperbox {

using namespace host;
WorkerClient::WorkerClient() : m_connection(std::make_unique<host::WorkerConnection>(true)) {}
WorkerClient::~WorkerClient() = default;

bool WorkerClient::start(LaunchOptions options) { return m_connection->start(std::move(options)); }

void WorkerClient::stop() { m_connection->stop(); }

State WorkerClient::state() const noexcept { return m_connection->state(); }

std::uint64_t WorkerClient::restartCount() const noexcept { return m_connection->restartCount(); }

std::uint64_t WorkerClient::documentEpoch() const noexcept { return m_connection->documentEpoch(); }

::paperbox::model::SandboxStatus WorkerClient::sandboxStatus() const { return m_connection->workerInfo().sandbox; }

std::string WorkerClient::engineVersion() const { return m_connection->workerInfo().engineVersion; }

bool WorkerClient::usesSystemMuPdf() const { return m_connection->workerInfo().systemMuPdf; }

void WorkerClient::commitSessionReady() { m_connection->commitSessionReady(); }

void WorkerClient::commitSessionFailed() { m_connection->commitSessionFailed(); }

void WorkerClient::setEventWakeup(std::function<void()> wakeup) { m_connection->setEventWakeup(std::move(wakeup)); }

std::deque<Event> WorkerClient::takeEvents() { return m_connection->takeEvents(); }

bool WorkerClient::isConnected() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.isConnected(); });
}

std::optional<std::uint64_t> WorkerClient::workerMemoryBytes() const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.workerMemoryBytes(); });
}

::paperbox::model::OpenStatus WorkerClient::open(const std::filesystem::path& path, const std::string& password,
                                                 std::vector<::paperbox::model::PageInfo>* pages,
                                                 ::paperbox::model::DocumentType type) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.open(path, password, pages, type); },
                                ::paperbox::model::OpenStatus::Failed);
}

::paperbox::model::OpenStatus WorkerClient::openData(std::span<const std::byte> data, const std::string& password,
                                                     std::vector<::paperbox::model::PageInfo>* pages,
                                                     ::paperbox::model::DocumentType type) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.openData(data, password, pages, type); },
                                ::paperbox::model::OpenStatus::Failed);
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

std::vector<::paperbox::model::TextBox> WorkerClient::getTextBoxesForPage(int page, double dpiX, double dpiY,
                                                                          bool skipAnnots, bool* success) const
{
    if (success)
        *success = false;
    return m_connection->invoke(
        [&](WorkerSession& session) { return session.getTextBoxesForPage(page, dpiX, dpiY, skipAnnots, success); });
}

std::optional<std::uint64_t> WorkerClient::startOcrPage(int page, const std::string& language, int dpi) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.startOcrPage(page, language, dpi); });
}

::paperbox::model::OcrResult WorkerClient::ocrResult(std::uint64_t id) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.ocrResult(id); });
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

bool WorkerClient::modifyAnnotation(int page, const std::string& handle,
                                    const ::paperbox::model::Annotation& annotation, bool appearance) const
{
    return m_connection->invoke(
        [&](WorkerSession& session) { return session.modifyAnnotation(page, handle, annotation, appearance); });
}

bool WorkerClient::removeAnnotation(int page, const std::string& handle) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.removeAnnotation(page, handle); });
}

std::optional<std::vector<::paperbox::model::OutputFormatInfo>> WorkerClient::outputFormats() const
{
    return m_connection->invoke([](WorkerSession& session) { return session.outputFormats(); });
}

bool WorkerClient::exportDocument(const std::filesystem::path& target,
                                  const ::paperbox::model::ExportOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.exportDocument(target, options); });
}

std::optional<std::uint64_t> WorkerClient::startExport(const std::filesystem::path& target,
                                                       const ::paperbox::model::ExportOptions& options) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.startExport(target, options); });
}

::paperbox::model::SignResponse WorkerClient::signToFile(::paperbox::model::SignOptions request,
                                                         SigningProvider provider,
                                                         const std::filesystem::path& target) const
{
    return m_connection->invoke(
        [&](WorkerSession& session) {
            return session.signToFile({{}, std::move(request)}, std::move(provider), target);
        },
        ::paperbox::model::SignResponse{::paperbox::model::SigningResult::GenericError, "worker is unavailable"});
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

bool WorkerClient::setSettings(const ::paperbox::model::DocumentSettings& settings) const
{
    return m_connection->invoke([&](WorkerSession& session) { return session.setSettings(settings); });
}

RenderJob WorkerClient::renderAsync(int page, int width, int height, std::optional<::paperbox::model::RenderTile> tile,
                                    bool includeLinks) const
{
    auto state = std::make_shared<host::detail::CancellationState>();
    auto result = m_connection->enqueue(
        [page, width, height, tile, state, includeLinks](WorkerSession& session) {
            {
                const std::lock_guard lock(state->mutex);
                if (state->requested)
                    return RenderResult{};
            }
            RenderResult result;
            result.frame = session.render(page, width, height, tile, state->descriptor.get(),
                                          includeLinks ? &result.links : nullptr);
            return result;
        },
        RenderResult{},
        [state] {
            const std::lock_guard lock(state->mutex);
            state->ready.notify_all();
        });
    return RenderJob(std::move(state), std::move(result));
}

} // namespace paperbox
