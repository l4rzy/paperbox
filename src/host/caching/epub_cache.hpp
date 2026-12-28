// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CACHING_EPUB_CACHE_HPP
#define PAPERBOX_HOST_CACHING_EPUB_CACHE_HPP

#include "host/caching/cache_file.hpp"
#include <paperbox/model/types.hpp>

namespace paperbox::host::caching::epub {

struct CacheEntry {
    std::optional<Bytes> accelerator;
    std::optional<std::vector<::paperbox::model::OutlineNode>> outline;
};

class Cache {
public:
    /// The key includes the canonical source path, file size, and layout settings.
    /// An empty root disables persistence.
    static std::filesystem::path cacheFilePath(const std::filesystem::path& root,
                                               const std::filesystem::path& source,
                                               const ::paperbox::model::DocumentSettings& settings);
    static Bytes layoutKey(const ::paperbox::model::DocumentSettings& settings);
    static std::optional<CacheEntry> loadAt(const std::filesystem::path& path);
    static bool saveAcceleratorAt(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);
    static bool saveOutlineAt(const std::filesystem::path& path,
                              const std::vector<::paperbox::model::OutlineNode>& outline);
};

} // namespace paperbox::host::caching::epub
#endif
