// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/pdf_toc_cache.hpp"
#include "host/caching/cache_file.hpp"
#include "host/caching/epub_cache.hpp"

#include "internal/model/document_fingerprint.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace paperbox::host::caching::pdf {
namespace {

bool validateNodes(const std::vector<::paperbox::model::OutlineNode>& nodes,
                   int pages,
                   std::size_t depth,
                   std::size_t& count)
{
    if (depth > 8 || nodes.size() > 5000 - count)
        return false;
    count += nodes.size();
    for (const auto& node : nodes) {
        const auto& viewport = node.link.viewport;
        if (node.title.empty() || node.title.size() > 160 || !node.link.valid || node.link.external
            || !node.link.uri.empty() || viewport.page < 0 || viewport.page >= pages
            || viewport.coordinateMask
                != (::paperbox::model::Viewport::CoordinateX | ::paperbox::model::Viewport::CoordinateY)
            || !std::isfinite(viewport.normalizedX) || !std::isfinite(viewport.normalizedY) || viewport.normalizedX < 0
            || viewport.normalizedX > 1 || viewport.normalizedY < 0 || viewport.normalizedY > 1
            || !validateNodes(node.children, pages, depth + 1, count))
            return false;
    }
    return true;
}

} // namespace

std::filesystem::path tocCachePath(const std::filesystem::path& root, int sourceFd)
{
    if (root.empty())
        return { };
    struct stat before { }, after { };
    if (::fstat(sourceFd, &before) != 0 || !S_ISREG(before.st_mode) || before.st_size < 0)
        return { };
    constexpr char domain[] = "pdf-generated-toc-v9";
    ::paperbox::internal::DocumentFingerprint hash;
    hash.addData({ domain, sizeof(domain) });
    std::array<char, 65536> buffer;
    off_t offset = 0;
    while (offset < before.st_size) {
        const auto count = static_cast<std::size_t>(std::min<off_t>(before.st_size - offset, buffer.size()));
        const auto bytes = ::pread(sourceFd, buffer.data(), count, offset);
        if (bytes < 0 && errno == EINTR)
            continue;
        if (bytes <= 0)
            return { };
        hash.addData({ buffer.data(), static_cast<std::size_t>(bytes) });
        offset += bytes;
    }
    if (::fstat(sourceFd, &after) != 0 || before.st_size != after.st_size
        || before.st_mtim.tv_sec != after.st_mtim.tv_sec || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || before.st_ctim.tv_sec != after.st_ctim.tv_sec || before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
        return { };
    return root / PdfTocDirectory / (hash.hexDigest() + ".bin");
}

std::optional<std::vector<::paperbox::model::OutlineNode>> loadToc(const std::filesystem::path& cachePath,
                                                                   int pageCount)
{
    if (cachePath.empty() || pageCount < 0)
        return std::nullopt;
    // Reuse the bounded, versioned outline container used by EPUB. PDF entries
    // have their own content-addressed namespace and never contain accelerators.
    auto entry = epub::Cache::loadAt(cachePath);
    if (!entry)
        return std::nullopt;
    if (!entry->outline || entry->accelerator) {
        removeInvalid(cachePath);
        return std::nullopt;
    }
    std::size_t count = 0;
    if (!validateNodes(*entry->outline, pageCount, 0, count)) {
        removeInvalid(cachePath);
        return std::nullopt;
    }
    return std::move(entry->outline);
}

bool saveToc(const std::filesystem::path& cachePath,
             int pageCount,
             const std::vector<::paperbox::model::OutlineNode>& nodes)
{
    std::size_t count = 0;
    return !cachePath.empty() && pageCount >= 0 && validateNodes(nodes, pageCount, 0, count)
        && epub::Cache::saveOutlineAt(cachePath, nodes);
}

} // namespace paperbox::host::caching::pdf
