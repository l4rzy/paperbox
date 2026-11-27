// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/command_service.hpp"
#include "runtime/response.hpp"
#include "sys/sys.hpp"

#include <algorithm>
#include <paperbox/model/export.hpp>

namespace paperbox::worker::runtime {

using namespace ::paperbox::model;
using namespace ::paperbox::internal::protocol;

// =============================================================================
// Document Saving & Asynchronous Export
// =============================================================================

std::vector<OutputFormatInfo> CommandService::outputFormats() const
{
    auto formats = hasOpenDocument() ? m_document->outputFormats() : std::vector<OutputFormatInfo>{};
    if (m_exportJobs.eventFd() < 0) {
        for (auto& format : formats)
            std::erase_if(format.profiles, [](const auto& p) { return p.asynchronous && !p.synchronous; });
        std::erase_if(formats, [](const auto& format) { return format.profiles.empty(); });
    }
    return formats;
}

ResponseMessage CommandService::exportResponse(std::uint64_t id, const ExportRequest& payload, int outputFd,
                                               int inputFd)
{
    sys::FileDescriptor output(outputFd), input(inputFd);
    if (!hasOpenDocument())
        return failure(id, ErrorCode::NotOpen, "export", "no document is open");
    std::string error;
    const auto formats = outputFormats();
    if (!findExportProfile(formats, payload.options, payload.asynchronous, m_document->pageCount(), &error))
        return failure(id, ErrorCode::Unavailable, "export", error);
    if (!payload.asynchronous) {
        if (!m_document->exportFd(output.release(), payload.options, false, &error))
            return failure(id, ErrorCode::Internal, "export", error);
        return success(id);
    }
    auto job = m_exportJobs.submit(input.release(), output.release(), m_settings, payload.options, m_document->type());
    if (!job)
        return failure(id, ErrorCode::ResourceLimit, "export", "export capacity is unavailable");
    return success(id, JobResponse{*job});
}

int CommandService::exportCompletionFd() const noexcept { return m_exportJobs.eventFd(); }

std::vector<::paperbox::signal::ExportProgressEvent> CommandService::drainExportNotifications()
{
    return m_exportJobs.drainNotifications();
}

} // namespace paperbox::worker::runtime
