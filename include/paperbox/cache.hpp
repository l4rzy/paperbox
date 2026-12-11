// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_CACHE_HPP
#define PAPERBOX_CACHE_HPP

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <paperbox/model/types.hpp>
#include <span>
#include <string_view>
#include <vector>

namespace paperbox {

/// An empty root disables caching. OCR box coordinates are normalized to the page.
/// An empty vector represents a hit with no boxes. A miss returns std::nullopt.
/// Lookup prefers the requested DPI, then higher supported DPIs in descending order.
[[nodiscard]] std::optional<std::vector<model::TextBox>> loadCachedOcr(const std::filesystem::path& root,
                                                                       std::string_view documentHash, int page,
                                                                       std::string_view language, int dpi);

/// Stores recognized text and bounds. Line-ending markers are not persisted.
bool storeCachedOcr(const std::filesystem::path& root, std::string_view documentHash, int page,
                    std::string_view language, int dpi, std::span<const model::TextBox> boxes);

/// Cache trees managed by the maintenance helpers.
enum class CacheKind { All, Ocr, EpubAccelerator, PdfToc };

/// Bytes counted for each cache kind and the number of inspection errors.
struct CacheUsage {
    /// Bytes occupied by OCR cache entries.
    std::uint64_t ocrBytes = 0;
    /// Bytes occupied by EPUB accelerator cache entries.
    std::uint64_t epubAcceleratorBytes = 0;
    /// Bytes occupied by PDF outline cache entries.
    std::uint64_t pdfTocBytes = 0;
    /// Number of entries or directories that could not be inspected.
    int errors = 0;

    /// Sum of all reported cache-tree sizes.
    [[nodiscard]] std::uint64_t totalBytes() const noexcept { return ocrBytes + epubAcceleratorBytes + pdfTocBytes; }
};

/// Counts removed entries and any errors encountered during cleanup.
struct CacheCleanup {
    /// Number of cache files removed.
    int filesRemoved = 0;
    /// Number of empty cache directories removed.
    int dirsRemoved = 0;
    /// Number of entries that could not be removed or inspected.
    int errors = 0;
};

/// Reports storage in the known cache trees, excluding staged writes.
/// All maintenance operations skip symlinks and treat an empty root as disabled.
[[nodiscard]] CacheUsage measureCacheUsage(const std::filesystem::path& root);

/// Removes cached files in the selected trees and prunes empty subdirectories.
[[nodiscard]] CacheCleanup clearCaches(const std::filesystem::path& root, CacheKind kind);

/// Removes files whose last modification time is at or before the cutoff.
[[nodiscard]] CacheCleanup pruneCaches(const std::filesystem::path& root, std::chrono::system_clock::time_point cutoff);

} // namespace paperbox
#endif
