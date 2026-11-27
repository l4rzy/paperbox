// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_WORKER_SYS_SYS_HPP
#define PAPERBOX_WORKER_SYS_SYS_HPP

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <sys/mman.h>

#include <paperbox/file_descriptor.hpp>

namespace paperbox::worker::sys {

using FileDescriptor = ::paperbox::FileDescriptor;

/**
 * RAII wrapper managing an anonymous shared memory virtual address mapping (mmap).
 *
 * Guarantees automated munmap on destruction. Non-copyable, move-only.
 */
class Mapping {
  public:
    Mapping() = default;
    Mapping(void* address, std::size_t size) noexcept;
    ~Mapping();
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
    Mapping(Mapping&&) noexcept;
    Mapping& operator=(Mapping&&) noexcept;

    /// Returns pointer to the mapped virtual address space, or nullptr if invalid.
    [[nodiscard]] void* data() const noexcept;

    /// Returns true if the memory mapping is active and valid.
    [[nodiscard]] explicit operator bool() const noexcept;

    /// Unmaps the memory region and resets to an unmapped state.
    void reset() noexcept;

  private:
    void* m_address = MAP_FAILED;
    std::size_t m_size = 0;
};

/// Creates a non-blocking Linux eventfd descriptor (EFD_NONBLOCK | EFD_CLOEXEC).
std::optional<FileDescriptor> createEventFd(std::string* error = nullptr);

/// Creates a fixed-size anonymous in-memory file descriptor. The returned
/// descriptor has MFD_CLOEXEC and F_SEAL_SHRINK | F_SEAL_GROW applied.
std::optional<FileDescriptor> createMemfd(std::string_view name, std::size_t size, std::string* error = nullptr);

} // namespace paperbox::worker::sys
#endif // PAPERBOX_WORKER_SYS_SYS_HPP
