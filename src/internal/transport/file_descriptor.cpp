// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <paperbox/file_descriptor.hpp>
#include <unistd.h>
#include <utility>

namespace paperbox {

FileDescriptor::FileDescriptor() noexcept = default;

FileDescriptor::FileDescriptor(int fd) noexcept
    : m_fd(fd)
{
}

FileDescriptor::~FileDescriptor()
{
    reset();
}

FileDescriptor::FileDescriptor(FileDescriptor&& other) noexcept
    : m_fd(other.release())
{
}

FileDescriptor& FileDescriptor::operator=(FileDescriptor&& other) noexcept
{
    if (this != &other)
        reset(other.release());
    return *this;
}

int FileDescriptor::get() const noexcept
{
    return m_fd;
}

FileDescriptor::operator bool() const noexcept
{
    return m_fd >= 0;
}

int FileDescriptor::release() noexcept
{
    return std::exchange(m_fd, -1);
}

void FileDescriptor::reset(int fd) noexcept
{
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = fd;
}

} // namespace paperbox
