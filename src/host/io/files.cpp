// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/io/output_file.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace paperbox {

namespace host::detail {

struct FileStorage {
    ::paperbox::FileDescriptor fd;
    std::filesystem::path cleanupPath;

    ~FileStorage()
    {
        if (!cleanupPath.empty())
            ::unlink(cleanupPath.c_str());
    }
};

} // namespace host::detail

namespace {

bool fail(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
    return false;
}

bool validPath(const std::filesystem::path& path, std::string* error)
{
    if (path.empty() || path.native().find('\0') != std::string::npos)
        return fail(error, "empty path or embedded NUL");
    return true;
}

std::unique_ptr<::paperbox::host::detail::FileStorage> createTemporary(const std::filesystem::path& pattern,
                                                                       int suffixLength, std::string* error)
{
    if (!validPath(pattern, error))
        return {};
    auto storage = std::make_unique<::paperbox::host::detail::FileStorage>();
    auto name = pattern.native();
    storage->fd.reset(::mkostemps(name.data(), suffixLength, O_CLOEXEC));
    if (!storage->fd) {
        fail(error, std::strerror(errno));
        return {};
    }
    storage->cleanupPath = name;
    return storage;
}

::paperbox::FileDescriptor reopenReader(int fd, std::string* error)
{
    if (fd < 0) {
        fail(error, "input file is closed");
        return {};
    }
    ::paperbox::FileDescriptor result(::open(("/proc/self/fd/" + std::to_string(fd)).c_str(), O_RDONLY | O_CLOEXEC));
    if (!result)
        fail(error, std::strerror(errno));
    return result;
}

bool writeAll(int fd, std::span<const std::byte> bytes, std::string* error)
{
    while (!bytes.empty()) {
        const auto count = std::min(bytes.size(), static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
        const auto written = ::write(fd, bytes.data(), count);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return fail(error, written == 0 ? "zero-length input write" : std::strerror(errno));
        bytes = bytes.subspan(static_cast<std::size_t>(written));
    }
    return true;
}

} // namespace

InputFile::InputFile() = default;
const std::filesystem::path& InputFile::path() const noexcept { return m_path; }
InputFile::~InputFile() = default;
InputFile::InputFile(InputFile&&) noexcept = default;
InputFile& InputFile::operator=(InputFile&&) noexcept = default;

std::optional<InputFile> InputFile::open(const std::filesystem::path& path, std::string* error)
{
    if (!validPath(path, error))
        return std::nullopt;
    InputFile result;
    result.m_storage = std::make_unique<::paperbox::host::detail::FileStorage>();
    // Inspect the opened inode without waiting for a writer on a FIFO.
    result.m_storage->fd.reset(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC));
    if (!result.m_storage->fd) {
        fail(error, std::strerror(errno));
        return std::nullopt;
    }
    struct stat info{};
    if (::fstat(result.descriptor(), &info) != 0) {
        fail(error, std::strerror(errno));
        return std::nullopt;
    }
    if (!S_ISREG(info.st_mode)) {
        fail(error, "document input is not a regular file");
        return std::nullopt;
    }
    result.m_path = path;
    return result;
}

std::optional<InputFile> InputFile::borrow(int fd, std::string* error)
{
    const int flags = ::fcntl(fd, F_GETFL);
    struct stat original{};
    if (flags < 0 || ::fstat(fd, &original) != 0) {
        fail(error, std::strerror(errno));
        return std::nullopt;
    }
    if ((flags & O_ACCMODE) == O_WRONLY || (flags & O_PATH) || !S_ISREG(original.st_mode)) {
        fail(error, "document input must be a readable regular file");
        return std::nullopt;
    }
    auto reader = reopenReader(fd, error);
    if (!reader)
        return std::nullopt;
    struct stat reopened{};
    if (::fstat(reader.get(), &reopened) != 0 || original.st_dev != reopened.st_dev ||
        original.st_ino != reopened.st_ino) {
        fail(error, "independent reader does not identify the borrowed file");
        return std::nullopt;
    }
    InputFile result;
    result.m_storage = std::make_unique<::paperbox::host::detail::FileStorage>();
    result.m_storage->fd = std::move(reader);
    return result;
}

std::optional<InputFile> InputFile::stage(std::span<const std::byte> bytes, const std::filesystem::path& directory,
                                          std::string* error)
{
    if (!validPath(directory, error))
        return std::nullopt;
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(directory, ec);
    if (ec) {
        fail(error, ec.message());
        return std::nullopt;
    }
    InputFile result;
    result.m_storage = createTemporary(absolute / "data-XXXXXX.pdf", 4, error);
    if (!result.m_storage || !writeAll(result.m_storage->fd.get(), bytes, error))
        return std::nullopt;
    auto reader = reopenReader(result.m_storage->fd.get(), error);
    if (!reader)
        return std::nullopt;
    result.m_storage->fd = std::move(reader);
    result.m_path = result.m_storage->cleanupPath;
    return result;
}

int InputFile::descriptor() const noexcept { return m_storage ? m_storage->fd.get() : -1; }

::paperbox::FileDescriptor InputFile::openReader(std::string* error) const { return reopenReader(descriptor(), error); }

host::OutputFile::OutputFile() = default;
host::OutputFile::~OutputFile() = default;
host::OutputFile::OutputFile(host::OutputFile&&) noexcept = default;
host::OutputFile& host::OutputFile::operator=(host::OutputFile&&) noexcept = default;

std::optional<host::OutputFile> host::OutputFile::create(const std::filesystem::path& target, std::string* error)
{
    if (!validPath(target, error))
        return std::nullopt;
    std::error_code ec;
    auto absolute = std::filesystem::absolute(target, ec);
    if (ec) {
        fail(error, ec.message());
        return std::nullopt;
    }
    host::OutputFile result;
    result.m_storage =
        createTemporary(absolute.parent_path() / (std::string(OutputStagingPrefix) + "XXXXXX"), 0, error);
    if (!result.m_storage)
        return std::nullopt;
    result.m_target = std::move(absolute);
    return result;
}

int host::OutputFile::descriptor() const noexcept { return m_storage ? m_storage->fd.get() : -1; }

const std::filesystem::path& host::OutputFile::stagedPath() const noexcept
{
    static const std::filesystem::path empty;
    return m_storage ? m_storage->cleanupPath : empty;
}

bool host::OutputFile::write(std::span<const std::byte> bytes, std::string* error)
{
    if (!m_storage || m_storage->cleanupPath.empty())
        return fail(error, "output file is closed or already published");
    return writeAll(descriptor(), bytes, error);
}

bool host::OutputFile::commit(std::string* error)
{
    if (!m_storage || m_storage->cleanupPath.empty())
        return fail(error, "output file is closed or already published");
    while (::fsync(descriptor()) != 0) {
        if (errno != EINTR)
            return fail(error, std::strerror(errno));
    }
    if (::rename(m_storage->cleanupPath.c_str(), m_target.c_str()) != 0)
        return fail(error, std::strerror(errno));
    m_storage->cleanupPath.clear();
    return true;
}

} // namespace paperbox
