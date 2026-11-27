// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_RENDER_JOB_HPP
#define PAPERBOX_RENDER_JOB_HPP

#include <chrono>
#include <future>
#include <memory>
#include <paperbox/frame.hpp>
#include <paperbox/model/types.hpp>

namespace paperbox {

namespace host::detail {
struct CancellationState;
}

struct RenderResult {
    /// Empty if the render failed or was cancelled.
    RenderedFrame frame;
    ::paperbox::model::RenderLinks links;
};

/// Move-only handle to a render submission. Dropping the handle lets the
/// submission continue. The host drains any active exchange after cancel().
class RenderJob {
  public:
    RenderJob(RenderJob&&) noexcept;
    RenderJob& operator=(RenderJob&&) noexcept;
    /// Returns true when the result is ready or cancellation has been requested.
    bool waitFor(std::chrono::milliseconds timeout) const;
    /// Waits for and consumes the result, or returns an empty result on cancellation.
    /// Call once on a job that still owns its submission.
    RenderResult take();
    /// Requests cancellation and wakes callers waiting on the job.
    void cancel() const;

  private:
    friend class WorkerClient;

    RenderJob(std::shared_ptr<host::detail::CancellationState> state, std::future<RenderResult> result);

    std::shared_ptr<host::detail::CancellationState> m_state;
    std::future<RenderResult> m_result;
};

} // namespace paperbox

#endif
