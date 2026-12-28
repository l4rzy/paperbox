// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_TEST_FRAME_FIXTURE_HPP
#define PAPERBOX_TEST_FRAME_FIXTURE_HPP

#include "internal/protocol/types.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "internal/transport/frame_buffer.hpp"

namespace paperbox::test {

/// Small padded RGBA frame. Duplicate descriptors are consumed by the host.
struct FrameFixture {
    ::paperbox::internal::protocol::RenderFrame frame {
        1, 1, 1, 2, 2, 12, ::paperbox::internal::protocol::PixelFormatRgba8888
    };
    ::paperbox::internal::ipc::FrameBufferHeader header { ::paperbox::internal::ipc::FRAME_SHM_MAGIC,
                                                          ::paperbox::internal::ipc::FRAME_SHM_VERSION,
                                                          42,
                                                          2,
                                                          2,
                                                          12,
                                                          ::paperbox::internal::protocol::PixelFormatRgba8888,
                                                          { } };
    int fd = -1;

    FrameFixture() = default;
    FrameFixture(const FrameFixture&) = delete;
    FrameFixture& operator=(const FrameFixture&) = delete;

    ~FrameFixture()
    {
        if (fd >= 0)
            ::close(fd);
    }

    bool create(std::size_t size = sizeof(::paperbox::internal::ipc::FrameBufferHeader) + 24,
                int seals = F_SEAL_SHRINK | F_SEAL_GROW)
    {
        if (fd >= 0)
            ::close(fd);
        fd = ::memfd_create("test-render-frame", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (fd < 0 || ::ftruncate(fd, static_cast<off_t>(size)) != 0)
            return false;
        std::array<std::byte, sizeof(::paperbox::internal::ipc::FrameBufferHeader) + 24> bytes;
        bytes.fill(std::byte { 0x42 });
        std::memcpy(bytes.data(), &header, sizeof(header));
        const auto count = std::min(size, bytes.size());
        return ::pwrite(fd, bytes.data(), count, 0) == static_cast<ssize_t>(count)
            && ::fcntl(fd, F_ADD_SEALS, seals) == 0;
    }

    int duplicate() const { return ::fcntl(fd, F_DUPFD_CLOEXEC, 0); }
};

} // namespace paperbox::test

#endif
