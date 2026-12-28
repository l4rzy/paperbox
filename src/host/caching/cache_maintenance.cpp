// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/cache_file.hpp"
#include "host/io/output_file.hpp"
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <paperbox/cache.hpp>
#include <paperbox/file_descriptor.hpp>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace paperbox {
namespace {

using namespace host::caching;

struct CacheTree {
    CacheKind kind;
    const char* name;
    std::uint64_t CacheUsage::* bytes;
};

constexpr CacheTree cacheTrees[] = {
    { CacheKind::Ocr, OcrDirectory, &CacheUsage::ocrBytes },
    { CacheKind::EpubAccelerator, EpubAcceleratorDirectory, &CacheUsage::epubAcceleratorBytes },
    { CacheKind::PdfToc, PdfTocDirectory, &CacheUsage::pdfTocBytes },
};

FileDescriptor openDirectory(int parent, const char* name, int& errors)
{
    FileDescriptor fd(::openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (fd && ::faccessat(fd.get(), ".", X_OK, AT_EACCESS) != 0) {
        ++errors;
        return { };
    }
    if (!fd && errno != ENOENT) {
        struct stat status { };
        const int found = ::fstatat(parent, name, &status, AT_SYMLINK_NOFOLLOW);
        if (found == 0 ? !S_ISLNK(status.st_mode) : errno != ENOENT)
            ++errors;
    }
    return fd;
}

// Resolve children relative to open directories so a replaced path cannot
// make the walk follow a symlink. Visit directories after their contents.
template <class Visit> void visitCacheTree(FileDescriptor fd, int& errors, const Visit& visit)
{
    const auto closeDirectory = [](DIR* directory) {
        ::closedir(directory);
    };
    std::unique_ptr<DIR, decltype(closeDirectory)> directory(::fdopendir(fd.get()), closeDirectory);
    if (!directory) {
        ++errors;
        return;
    }
    const int parent = fd.release();
    for (;;) {
        errno = 0;
        const auto* entry = ::readdir(directory.get());
        if (!entry) {
            if (errno)
                ++errors;
            return;
        }
        const std::string_view name(entry->d_name);
        if (name == "." || name == "..")
            continue;
        struct stat status { };
        if (::fstatat(parent, entry->d_name, &status, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno != ENOENT)
                ++errors;
            continue;
        }
        if (S_ISDIR(status.st_mode)) {
            auto child = openDirectory(parent, entry->d_name, errors);
            if (!child)
                continue;
            visitCacheTree(std::move(child), errors, visit);
        }
        if (S_ISDIR(status.st_mode) || S_ISREG(status.st_mode))
            visit(parent, entry->d_name, status);
    }
}

template <class Visit>
void visitCaches(const std::filesystem::path& root, CacheKind kind, int& errors, const Visit& visit)
{
    if (root.empty())
        return;
    if (root.native().find('\0') != std::string::npos) {
        ++errors;
        return;
    }
    // Strip trailing separators so O_NOFOLLOW also applies to roots ending in '/'.
    auto path = root;
    while (!path.parent_path().empty() && path != path.root_path() && (!path.has_filename() || path.filename() == "."))
        path = path.parent_path();
    auto rootFd = openDirectory(AT_FDCWD, path.c_str(), errors);
    if (!rootFd)
        return;
    for (const auto& tree : cacheTrees) {
        if (kind != CacheKind::All && kind != tree.kind)
            continue;
        auto fd = openDirectory(rootFd.get(), tree.name, errors);
        if (fd)
            visitCacheTree(std::move(fd), errors, [&](int parent, const char* name, const struct stat& status) {
                visit(tree, parent, name, status);
            });
    }
}

CacheCleanup removeCaches(const std::filesystem::path& root,
                          CacheKind kind,
                          std::optional<std::chrono::system_clock::time_point> cutoff)
{
    CacheCleanup result;
    visitCaches(root, kind, result.errors, [&](const CacheTree&, int parent, const char* name, const struct stat& st) {
        if (S_ISDIR(st.st_mode)) {
            if (::unlinkat(parent, name, AT_REMOVEDIR) == 0)
                ++result.dirsRemoved;
            else if (errno != ENOENT && errno != ENOTEMPTY && errno != EEXIST)
                ++result.errors;
            return;
        }
        if (cutoff) {
            const auto second = std::chrono::floor<std::chrono::seconds>(*cutoff);
            const auto modifiedSecond = std::chrono::sys_seconds(std::chrono::seconds(st.st_mtim.tv_sec));
            if (modifiedSecond > second
                || (modifiedSecond == second && std::chrono::nanoseconds(st.st_mtim.tv_nsec) > *cutoff - second))
                return;
        } else if (std::string_view(name).starts_with(host::OutputStagingPrefix)) {
            // Atomic writes may still be staging here.
            return;
        }
        if (::unlinkat(parent, name, 0) == 0)
            ++result.filesRemoved;
        else if (errno != ENOENT)
            ++result.errors;
    });
    return result;
}

} // namespace

CacheUsage measureCacheUsage(const std::filesystem::path& root)
{
    CacheUsage usage;
    visitCaches(
        root, CacheKind::All, usage.errors, [&](const CacheTree& tree, int, const char* name, const struct stat& st) {
            if (S_ISREG(st.st_mode) && !std::string_view(name).starts_with(host::OutputStagingPrefix))
                usage.*(tree.bytes) += static_cast<std::uint64_t>(st.st_size);
        });
    return usage;
}

CacheCleanup clearCaches(const std::filesystem::path& root, CacheKind kind)
{
    return removeCaches(root, kind, std::nullopt);
}

CacheCleanup pruneCaches(const std::filesystem::path& root, std::chrono::system_clock::time_point cutoff)
{
    return removeCaches(root, CacheKind::All, cutoff);
}

} // namespace paperbox
