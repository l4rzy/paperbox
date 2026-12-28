// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "internal/protocol/types.hpp"
#include <deque>
#include <functional>
#include <memory>
#include <paperbox/frame.hpp>
#include <string>
#include <unordered_map>

namespace paperbox::host {

struct FrameRelease {
    std::uint64_t session = 0, slotId = 0, leaseId = 0;
};

class FrameStore;

/// Used on the transport thread; only frame copies/destruction may run elsewhere.
class FrameStore {
public:
    FrameStore() = default;
    ~FrameStore();
    FrameStore(const FrameStore&) = delete;
    FrameStore& operator=(const FrameStore&) = delete;

    /// Wakeup runs under the release-queue lock on the releasing thread. It must
    /// not throw, block, or reenter this store; it only schedules a later drain.
    /// close() synchronizes with wakeup, so captured consumer pointers can then die.
    void start(std::uint64_t session, std::function<void()> wakeup);
    void close();
    /// Document close/open discards cached mappings without invalidating leases.
    void clearMappings();
    [[nodiscard]] std::deque<FrameRelease> takeReleases();

    /// Consumes descriptor on every path (-1 for an already mapped slot).
    /// Rejecting a pooled frame also queues its lease for release.
    [[nodiscard]] RenderedFrame acquire(const ::paperbox::internal::protocol::RenderFrame& frame,
                                        std::uint64_t requestId,
                                        int descriptor,
                                        std::string* error = nullptr);

private:
    friend struct ::paperbox::RenderedFrame::Storage;
    struct ReleaseQueue;
    std::shared_ptr<ReleaseQueue> m_releases;
    std::unordered_map<std::uint64_t, std::shared_ptr<RenderedFrame::Mapping>> m_slots;
};

} // namespace paperbox::host
