// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CACHING_OCR_CACHE_HPP
#define PAPERBOX_HOST_CACHING_OCR_CACHE_HPP
#include <filesystem>
#include <optional>
#include <paperbox/model/types.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace paperbox::host::caching::ocr {

struct CacheKey {
    std::string documentHash;
    std::string language;
    int dpi = 0;
    bool operator==(const CacheKey&) const = default;
};

/// Native OCR3 persistence. Empty roots disable caching. The v2 filename isolates
/// previous Qt cache entries. Inputs/outputs use UTF-8 and normalized rectangles.
class Cache {
  public:
    /// ASCII case normalization; valid non-ASCII UTF-8 identifiers are retained.
    static std::optional<CacheKey> normalizeKey(std::string_view documentHash, std::string_view language, int dpi = 0);
    static std::filesystem::path getCacheFilePath(const std::filesystem::path& root, const CacheKey& key, int page);
    /// An empty vector is a cache hit.
    static std::optional<std::vector<model::TextBox>> load(const std::filesystem::path& root, const CacheKey& key,
                                                           int page);
    static bool save(const std::filesystem::path& root, const CacheKey& key, int page,
                     std::span<const model::TextBox> boxes);
};

} // namespace paperbox::host::caching::ocr
#endif
