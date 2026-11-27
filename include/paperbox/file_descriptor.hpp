// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_FILE_DESCRIPTOR_HPP
#define PAPERBOX_FILE_DESCRIPTOR_HPP

namespace paperbox {

/// Owns a POSIX file descriptor. A default-constructed or released handle is empty.
class FileDescriptor {
  public:
    FileDescriptor() noexcept;
    /// Adopts the descriptor and closes it on destruction.
    explicit FileDescriptor(int fd) noexcept;
    ~FileDescriptor();
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    FileDescriptor(FileDescriptor&& other) noexcept;
    FileDescriptor& operator=(FileDescriptor&& other) noexcept;
    /// Borrows the stored descriptor. An empty handle returns -1.
    [[nodiscard]] int get() const noexcept;
    [[nodiscard]] explicit operator bool() const noexcept;
    /// Transfers ownership without closing the descriptor.
    [[nodiscard]] int release() noexcept;
    /// Closes the current descriptor and optionally adopts a different one.
    void reset(int fd = -1) noexcept;

  private:
    int m_fd = -1;
};
} // namespace paperbox

#endif
