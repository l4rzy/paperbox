// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CACHING_CACHE_FILE_HPP
#define PAPERBOX_HOST_CACHING_CACHE_FILE_HPP

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace paperbox::host::caching {

inline constexpr char OcrDirectory[] = "ocr";
inline constexpr char EpubAcceleratorDirectory[] = "epub_accel";
inline constexpr char PdfTocDirectory[] = "pdf_toc";

using Bytes = std::vector<std::uint8_t>;
/// Empty paths disable persistence; callers supply their own cache root.
std::optional<Bytes> readBounded(const std::filesystem::path& path, std::uint64_t maxBytes);
bool writeAtomically(const std::filesystem::path& path, std::span<const std::uint8_t> bytes);
void removeInvalid(const std::filesystem::path& path);

} // namespace paperbox::host::caching
#endif
