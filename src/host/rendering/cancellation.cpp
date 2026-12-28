// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/rendering/cancellation_state.hpp"
#include "internal/logging/logging.hpp"
#include "internal/transport/common.hpp"
#include <cstdint>
#include <fcntl.h>
#include <paperbox/render_job.hpp>
#include <sys/mman.h>
#include <unistd.h>

namespace paperbox {

RenderJob::RenderJob(RenderJob&&) noexcept = default;
RenderJob& RenderJob::operator=(RenderJob&&) noexcept = default;

RenderJob::RenderJob(std::shared_ptr<host::detail::CancellationState> state, std::future<Result<RenderedPage>> result)
    : m_state(std::move(state))
    , m_result(std::move(result))
{
}

::paperbox::host::detail::CancellationState::CancellationState()
    : cookie(MAP_FAILED)
{
    descriptor.reset(::memfd_create("paperbox-render-cancel", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (descriptor && ::ftruncate(descriptor.get(), ::paperbox::internal::ipc::RenderCookieBytes) == 0
        && ::fcntl(descriptor.get(), F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) == 0)
        cookie = ::mmap(nullptr,
                        ::paperbox::internal::ipc::RenderCookieBytes,
                        PROT_READ | PROT_WRITE,
                        MAP_SHARED,
                        descriptor.get(),
                        0);
    if (cookie == MAP_FAILED) {
        descriptor.reset();
        PAPERBOX_LOG(
            warning, "paperbox::host", "render cancellation cookie unavailable; active render will finish normally");
    }
}

::paperbox::host::detail::CancellationState::~CancellationState()
{
    if (cookie != MAP_FAILED)
        ::munmap(cookie, ::paperbox::internal::ipc::RenderCookieBytes);
}

void ::paperbox::host::detail::CancellationState::request()
{
    {
        const std::lock_guard lock(mutex);
        requested = true;
        // MuPDF supports this unsynchronized one-way abort update across processes.
        if (cookie != MAP_FAILED)
            *static_cast<volatile std::int32_t*>(cookie) = 1;
    }
    ready.notify_all();
}

void RenderJob::cancel() const
{
    m_state->request();
}

bool RenderJob::waitFor(std::chrono::milliseconds timeout) const
{
    std::unique_lock lock(m_state->mutex);
    return m_state->ready.wait_for(lock, timeout, [&] {
        return m_state->requested || m_result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
    });
}

Result<RenderedPage> RenderJob::takeResult()
{
    {
        std::unique_lock lock(m_state->mutex);
        m_state->ready.wait(lock, [&] {
            return m_state->requested || m_result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
        });
        if (m_state->requested)
            return std::unexpected(OperationError { model::ErrorCode::Cancelled, "render cancelled" });
    }
    return m_result.get();
}

} // namespace paperbox
