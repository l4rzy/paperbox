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

Result<std::vector<OutputFormatInfo>> WorkerSession::queryOutputFormats()
{
    auto formats = takeResponse<OutputFormatsResponse>(call(OutputFormatsRequest { }), "export format query");
    if (!formats)
        return std::unexpected(std::move(formats.error()));
    return std::move(formats->formats);
}

Result<void> WorkerSession::validateExport(const ExportOptions& options, bool asynchronous)
{
    std::string_view reason;
    if (!isValidExportOptions(options, &reason))
        return std::unexpected(OperationError { ErrorCode::InvalidRequest, std::string(reason) });
    auto formats = queryOutputFormats();
    if (!formats)
        return std::unexpected(std::move(formats.error()));
    // The worker checks the current page count after claiming descriptors.
    std::string error;
    if (!findExportProfile(*formats, options, asynchronous, std::numeric_limits<std::int32_t>::max(), &error))
        return std::unexpected(OperationError { ErrorCode::Unavailable, std::move(error) });
    return { };
}

Result<void> WorkerSession::exportToFile(const std::filesystem::path& target, const ExportOptions& options)
{
    if (isConnected() && !m_sourceFile)
        return std::unexpected(OperationError { ErrorCode::NotOpen, "no document is open" });
    if (auto supported = validateExport(options, false); !supported)
        return supported;

    std::string error;
    auto file = OutputFile::create(target, &error);
    if (!file)
        return std::unexpected(OperationError { ErrorCode::Io, "could not stage export output: " + error });
    ExportRequest request { { }, { }, options, false };
    request.output.transferId = m_nextTransfer++;
    if (!m_fd.send(request.output.transferId, file->descriptor(), &error))
        return std::unexpected(OperationError { ErrorCode::Unavailable, "could not send export output: " + error });
    auto response = takeResponse<std::monostate>(call(std::move(request)), "export");
    if (!response)
        return std::unexpected(std::move(response.error()));
    if (!file->commit(&error))
        return std::unexpected(OperationError { ErrorCode::Io, "could not publish export: " + error });
    return { };
}

Result<std::uint64_t> WorkerSession::submitExport(const std::filesystem::path& target, const ExportOptions& options)
{
    if (!isConnected())
        return std::unexpected(OperationError { ErrorCode::Unavailable, "worker is unavailable" });
    if (m_export)
        return std::unexpected(OperationError { ErrorCode::ResourceLimit, "an export is already pending" });
    if (!m_sourceFile)
        return std::unexpected(OperationError { ErrorCode::NotOpen, "no document is open" });
    if (auto supported = validateExport(options, true); !supported)
        return std::unexpected(std::move(supported.error()));
    // The capability request can drain a disconnect and clear document state.
    if (!isConnected() || !m_sourceFile)
        return std::unexpected(
            OperationError { ErrorCode::Unavailable, "worker disconnected during export format query" });

    // Stage both descriptors before sending either over the side channel.
    std::string error;
    auto input = m_sourceFile->openReader(&error);
    if (!input)
        return std::unexpected(OperationError { ErrorCode::Io, "could not reopen source for export: " + error });
    auto file = OutputFile::create(target, &error);
    if (!file)
        return std::unexpected(OperationError { ErrorCode::Io, "could not stage export output: " + error });

    ExportRequest request { { }, { }, options, true };
    request.output.transferId = m_nextTransfer++;
    if (!m_fd.send(request.output.transferId, file->descriptor(), &error))
        return std::unexpected(OperationError { ErrorCode::Unavailable, "could not send export output: " + error });

    request.input.transferId = m_nextTransfer++;
    if (!m_fd.send(request.input.transferId, input.get(), &error)) {
        // The worker cannot claim the queued output descriptor without the request.
        PAPERBOX_LOG(warning, "paperbox::host", "could not send export source: " + error + "; aborting transport");
        abort();
        return std::unexpected(OperationError { ErrorCode::Unavailable, "could not send export source: " + error });
    }

    auto job = takeResponse<JobResponse>(call(std::move(request)), "export submission");
    if (!job)
        return std::unexpected(std::move(job.error()));
    if (job->jobId == 0)
        return std::unexpected(OperationError { ErrorCode::Internal, "worker returned an invalid export job ID" });

    m_export = PendingExport { std::move(*file), target, job->jobId };
    m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout::ExportMs);
    // Drain after registering the job so a fast export can publish its result.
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
            PAPERBOX_LOG(warning,
                         "paperbox::host",
                         "could not finalize export output for " + m_export->target.string() + ": " + finalizeError);
    }
    if (!delivered && error.empty())
        error = "export failed";
    m_export.reset();
    emitEvent(signal::ExportProgressEvent {
        jobId, 0, 0, delivered ? ExportPhase::Succeeded : ExportPhase::Failed, std::move(error) });
}

void WorkerSession::abandonExport()
{
    m_exportDeadline.reset();
    if (!m_export)
        return;
    PAPERBOX_LOG(
        debug, "paperbox::host", "export abandoned at document boundary (job " + std::to_string(m_export->jobId) + ")");
    m_export.reset();
}

} // namespace paperbox::host
