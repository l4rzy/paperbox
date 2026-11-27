// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/transport/worker_session.hpp"
#include "internal/logging/logging.hpp"
#include "internal/model/export.hpp"

#include <limits>
#include <utility>

namespace paperbox::host {

using namespace ::paperbox::model;
using namespace ::paperbox::internal::protocol;
namespace timeout = ::paperbox::internal::ipc::timeout;

// =============================================================================
// Document Saving & Asynchronous Export
// =============================================================================

std::optional<std::vector<OutputFormatInfo>> WorkerSession::outputFormats()
{
    auto response = call(OutputFormatsRequest{});
    if (!response || response->error)
        return std::nullopt;
    auto* formats = std::get_if<OutputFormatsResponse>(&response->payload);
    if (!formats)
        return std::nullopt;
    return std::move(formats->formats);
}

bool WorkerSession::canExport(const ExportOptions& options, bool asynchronous)
{
    if (!isValidExportOptions(options))
        return false;
    const auto formats = outputFormats();
    // The worker checks the current page count after claiming descriptors. The
    // host does not infer capabilities from an extension or stale open metadata.
    return formats && findExportProfile(*formats, options, asynchronous, std::numeric_limits<std::int32_t>::max());
}

bool WorkerSession::exportDocument(const std::filesystem::path& target, const ExportOptions& options)
{
    if (!canExport(options, false))
        return false;
    ExportRequest request{{}, {}, options, false};
    auto file = createOutputFile(target);
    if (!file)
        return false;
    request.output.transferId = m_nextTransfer++;
    std::string error;
    if (!m_fd.send(request.output.transferId, file->descriptor(), &error)) {
        PAPERBOX_LOG(warning, "paperbox::host", "could not send output FD for " + target.string() + ": " + error);
        return false;
    }
    auto response = call(std::move(request));
    if (!response) {
        PAPERBOX_LOG(warning, "paperbox::host", "worker did not answer the write request for " + target.string());
        return false;
    }
    if (response->error) {
        PAPERBOX_LOG(warning, "paperbox::host",
               "worker failed to write " + target.string() + ": " + response->error->message);
        return false;
    }
    if (!file->commit(&error)) {
        PAPERBOX_LOG(warning, "paperbox::host", "could not finalize output for " + target.string() + ": " + error);
        return false;
    }
    return true;
}

std::optional<OutputFile> WorkerSession::createOutputFile(const std::filesystem::path& target)
{
    std::string error;
    auto file = OutputFile::create(target, &error);
    if (!file)
        PAPERBOX_LOG(warning, "paperbox::host",
                     "could not create temporary file for " + target.string() + ": " + error);
    return file;
}

std::optional<std::uint64_t> WorkerSession::startExport(const std::filesystem::path& target,
                                                        const ExportOptions& options)
{
    // One export at a time, using an independent reader of the opened source.
    if (!isConnected() || m_export || !m_sourceFile || !canExport(options, true))
        return std::nullopt;
    // The capability request can drain a disconnect and clear document state.
    if (!isConnected() || m_export || !m_sourceFile)
        return std::nullopt;

    // Every fallible local step precedes any FD send: a descriptor queued but
    // never claimed by its request would desynchronize the channel.
    ExportRequest request{{}, {}, options, true};
    auto input = m_sourceFile->openReader();
    if (!input) {
        PAPERBOX_LOG(warning, "paperbox::host", "could not reopen retained source for " + target.string());
        return std::nullopt;
    }

    auto file = createOutputFile(target);
    if (!file)
        return std::nullopt;
    const auto outputTransfer = m_nextTransfer++;
    std::string e;
    if (!m_fd.send(outputTransfer, file->descriptor(), &e)) {
        PAPERBOX_LOG(warning, "paperbox::host", "could not send output FD for " + target.string() + ": " + e);
        return std::nullopt;
    }

    const auto inputTransfer = m_nextTransfer++;
    if (!m_fd.send(inputTransfer, input.get(), &e)) {
        // The output descriptor is already queued, but no request will be sent
        // to claim it. Tear the session down so the orphaned packet cannot
        // desynchronize later FD exchanges.
        PAPERBOX_LOG(critical, "paperbox::host",
               "could not send input FD for " + target.string() + ": " + e + "; aborting transport");
        abort();
        return std::nullopt;
    }

    request.output.transferId = outputTransfer;
    request.input.transferId = inputTransfer;
    auto response = call(std::move(request));
    if (!response || response->error) {
        PAPERBOX_LOG(warning, "paperbox::host",
               "worker did not accept the async export for " + target.string() + ": " +
                   (response && response->error ? response->error->message : "no response"));
        return std::nullopt;
    }
    const auto* job = std::get_if<JobResponse>(&response->payload);
    if (!job || job->jobId == 0) {
        PAPERBOX_LOG(warning, "paperbox::host", "worker returned no export job id for " + target.string());
        return std::nullopt;
    }

    m_export = PendingExport{std::move(*file), target, job->jobId};
    m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout::ExportMs);
    // call() defers draining this request's buffered notifications until the
    // returned job is registered. A fast export may already have completed.
    processIncomingNotifications();
    return job->jobId;
}

void WorkerSession::completeExport(bool success, std::string error)
{
    if (!m_export)
        return;
    m_exportDeadline.reset();
    const auto jobId = m_export->jobId;
    bool delivered = false;
    if (success) {
        std::string finalizeError;
        delivered = m_export->file.commit(&finalizeError);
        if (!delivered)
            PAPERBOX_LOG(warning, "paperbox::host",
                   "could not finalize export output for " + m_export->target.string() + ": " + finalizeError);
    }
    if (!delivered && error.empty())
        error = "export failed";
    m_export.reset();
    emitEvent(signal::ExportProgressEvent{jobId, 0, 0, delivered ? ExportPhase::Succeeded : ExportPhase::Failed,
                                          std::move(error)});
}

void WorkerSession::abandonExport()
{
    m_exportDeadline.reset();
    if (!m_export)
        return;
    PAPERBOX_LOG(debug, "paperbox::host",
           "export abandoned at document boundary (job " + std::to_string(m_export->jobId) + ")");
    m_export.reset();
}

} // namespace paperbox::host
