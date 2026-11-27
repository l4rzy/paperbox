// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_LIMITS_HPP
#define PAPERBOX_LIMITS_HPP
#include <cstddef>
#include <cstdint>
namespace paperbox::limit {
/// Maximum byte size of one shared pixel frame.
inline constexpr std::uint32_t MaxSharedFrameBytes = 128U * 1024U * 1024U;

// Tiled renders allocate only the requested tile. Capped at 64K (4x the
// single-page limit) to bound validation and height*stride arithmetic while
// still allowing large virtual canvases; reserve 2px for MuPDF's one-pixel
// tile bleed when calculating the bounding box.
inline constexpr int MaxTiledRenderDimension = 65'534;

// --- Worker Settings Limits ---
inline constexpr std::int32_t MaxDocumentAntialiasing = 8;
inline constexpr std::int32_t MaxDocumentImageQuality = 2;
inline constexpr std::int64_t MinDocumentMemoryCacheBytes = 32LL * 1024 * 1024;
inline constexpr std::int64_t MaxDocumentMemoryCacheBytes = 256LL * 1024 * 1024;
/// Maximum width or height of a signature emblem in pixels.
inline constexpr std::uint32_t MaxSignatureEmblemDimension = 1024;

// --- EPUB / Content Limits ---
inline constexpr std::int32_t MinEpubFontSize = 10;
inline constexpr std::int32_t MaxEpubFontSize = 20;
/// Maximum Unicode code points in the decoded custom stylesheet.
inline constexpr std::size_t MaxEpubCustomCssCharacters = 1000;

// --- Annotation Geometry & Extras Limits ---
// Leave room for heavily marked-up pages and detailed freehand strokes.
inline constexpr std::size_t MaxAnnotationsPerPage = 2048;
inline constexpr std::size_t MaxAnnotationsPerDocument = 32'768;
inline constexpr std::size_t MaxAnnotationPoints = 4096;
inline constexpr std::size_t MaxAnnotationQuads = 4096;
inline constexpr std::size_t MaxAnnotationInkPaths = 1024;
inline constexpr std::size_t MaxAnnotationCalloutPoints = 3;
inline constexpr std::size_t MaxAnnotationInkPoints = 32'768;
inline constexpr std::size_t MaxStampImageBytes = 4U * 1024U * 1024U;
inline constexpr std::uint32_t MaxStampImageDimension = 1024;

} // namespace paperbox::limit
#endif // PAPERBOX_LIMITS_HPP
