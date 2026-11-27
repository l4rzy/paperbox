// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_FRAME_HPP
#define PAPERBOX_FRAME_HPP

#include <cstddef>
#include <memory>
#include <span>

namespace paperbox {

namespace host {
class FrameStore;
}

/// Copying retains the mapping and lease; final destruction never performs IPC.
/// RGBA8888 pixels remain readable after the store/client has been destroyed.
class RenderedFrame {
  public:
    RenderedFrame() noexcept;
    ~RenderedFrame();
    RenderedFrame(const RenderedFrame&) noexcept;
    RenderedFrame& operator=(const RenderedFrame&) noexcept;
    RenderedFrame(RenderedFrame&&) noexcept;
    RenderedFrame& operator=(RenderedFrame&&) noexcept;
    [[nodiscard]] explicit operator bool() const noexcept;

    /// Frame dimensions in pixels. An empty frame has zero dimensions.
    [[nodiscard]] int width() const noexcept;
    [[nodiscard]] int height() const noexcept;
    /// Number of bytes between row starts, including any padding.
    [[nodiscard]] int stride() const noexcept;
    /// Borrows height() * stride() bytes. Keep a copy of the frame alive while using the span.
    [[nodiscard]] std::span<const std::byte> pixels() const noexcept;

  private:
    friend class host::FrameStore;
    struct Mapping;
    struct Storage;
    std::shared_ptr<Storage> m_storage;
};

} // namespace paperbox

#endif
