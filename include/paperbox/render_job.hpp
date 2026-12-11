// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_RENDER_JOB_HPP
#define PAPERBOX_RENDER_JOB_HPP

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <paperbox/frame.hpp>
#include <paperbox/model/types.hpp>
#include <paperbox/result.hpp>

namespace paperbox {

namespace host::detail {
struct CancellationState;
}

/// Pixel dimensions and an optional crop on a zero-based page.
struct PageRenderRequest {
    /// Zero-based page index to render.
    int page = 0;
    /// Width of the full page render in pixels.
    int width = 0;
    /// Height of the full page render in pixels.
    int height = 0;
    /// Optional crop within the full render dimensions.
    std::optional<model::RenderTile> tile = {};
    /// Whether to include link metadata for the rendered region.
    bool includeLinks = false;
    /// Reject the request if this document has been closed or replaced.
    std::optional<std::uint64_t> documentEpoch = {};
};

/// Completed render output and its document epoch.
struct RenderedPage {
    /// RGBA8888 pixels and row geometry.
    RenderedFrame frame;
    /// Links extracted for the rendered region.
    model::RenderLinks links;
    /// Epoch of the document used by the worker for this render.
    std::uint64_t documentEpoch = 0;
};

/// Move-only handle to a render submission. Dropping the handle lets the
/// submission continue. The host drains any active exchange after cancel().
class RenderJob {
  public:
    /// Transfers the render submission.
    RenderJob(RenderJob&&) noexcept;
    /// Transfers the render submission, releasing the previous handle state.
    RenderJob& operator=(RenderJob&&) noexcept;
    /// Returns true when the result is ready or cancellation has been requested.
    bool waitFor(std::chrono::milliseconds timeout) const;
    /// Waits for and consumes the result, returning a frame and epoch or a structured error.
    /// Call once on a job that still owns its submission.
    [[nodiscard]] Result<RenderedPage> takeResult();
    /// Requests cancellation and wakes callers waiting on the job.
    void cancel() const;

  private:
    friend class WorkerClient;

    RenderJob(std::shared_ptr<host::detail::CancellationState> state, std::future<Result<RenderedPage>> result);

    std::shared_ptr<host::detail::CancellationState> m_state;
    std::future<Result<RenderedPage>> m_result;
};

} // namespace paperbox

#endif
