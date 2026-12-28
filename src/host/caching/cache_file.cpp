// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/cache_file.hpp"
#include "host/io/output_file.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace paperbox::host::caching {

std::optional<Bytes> readBounded(const std::filesystem::path& path, std::uint64_t maxBytes)
{
    if (path.empty() || path.native().find('\0') != std::string::npos)
        return std::nullopt;
    // Cache paths are untrusted: never block opening a FIFO or follow a symlink.
    ::paperbox::FileDescriptor file(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    struct stat info { };
    if (!file || ::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0
        || static_cast<std::uint64_t>(info.st_size) > maxBytes
        || static_cast<std::uint64_t>(info.st_size) > std::numeric_limits<std::size_t>::max())
        return std::nullopt;
    Bytes bytes(static_cast<std::size_t>(info.st_size));
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto count =
            std::min(bytes.size() - offset, static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
        const auto n = ::read(file.get(), bytes.data() + offset, count);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return std::nullopt;
        offset += static_cast<std::size_t>(n);
    }
    std::uint8_t extra;
    ssize_t n;
    do {
        n = ::read(file.get(), &extra, 1);
    } while (n < 0 && errno == EINTR);
    return n == 0 ? std::optional<Bytes>(std::move(bytes)) : std::nullopt;
}

bool writeAtomically(const std::filesystem::path& path, std::span<const std::uint8_t> bytes)
{
    if (path.empty() || path.native().find('\0') != std::string::npos)
        return false;
    std::error_code error;
    const auto parent = path.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, error);
    if (error)
        return false;
    auto output = OutputFile::create(path);
    return output && output->write(std::as_bytes(bytes)) && output->commit();
}

void removeInvalid(const std::filesystem::path& path)
{
    if (!path.empty() && path.native().find('\0') == std::string::npos)
        ::unlink(path.c_str());
}

} // namespace paperbox::host::caching
