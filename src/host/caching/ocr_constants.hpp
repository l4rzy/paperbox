// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CACHING_OCR_CONSTANTS_HPP
#define PAPERBOX_HOST_CACHING_OCR_CONSTANTS_HPP
#include <cstddef>
#include <cstdint>

namespace paperbox::host::caching::ocr::constant {

inline constexpr std::uint32_t CACHE_MAGIC = 0x4f435233; // OCR3: UTF-8 payload
inline constexpr std::size_t CACHE_HEADER_BYTES = 8;
inline constexpr std::uint32_t MAX_ITEMS_PER_PAGE = 1000000;
inline constexpr std::size_t MAX_CACHE_COMPRESSED_BYTES = 8 * 1024 * 1024;
inline constexpr std::size_t MAX_CACHE_RAW_BYTES = 64 * 1024 * 1024;

} // namespace paperbox::host::caching::ocr::constant
#endif
