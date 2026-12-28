// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_LIMITS_HPP
#define PAPERBOX_LIMITS_HPP
#include <cstddef>
#include <cstdint>

/// Resource and settings limits enforced by the public API and worker.
namespace paperbox::limit {

/// Maximum byte size of one shared pixel frame.
inline constexpr std::uint32_t MaxSharedFrameBytes = 128U * 1024U * 1024U;

/// Maximum width or height of a tiled render.
///
/// Tiled renders allocate only the requested tile. Capped at 64K (4x the
/// single-page limit) to bound validation and height*stride arithmetic while
/// still allowing large virtual canvases; reserve 2px for MuPDF's one-pixel
/// tile bleed when calculating the bounding box.
inline constexpr int MaxTiledRenderDimension = 65'534;

/// Maximum supported graphics antialiasing level.
inline constexpr std::int32_t MaxDocumentAntialiasing = 8;
/// Maximum supported image-quality level.
inline constexpr std::int32_t MaxDocumentImageQuality = 2;
/// Minimum document-engine memory-cache size in bytes.
inline constexpr std::int64_t MinDocumentMemoryCacheBytes = 32LL * 1024 * 1024;
/// Maximum document-engine memory-cache size in bytes.
inline constexpr std::int64_t MaxDocumentMemoryCacheBytes = 256LL * 1024 * 1024;
/// Maximum width or height of a signature emblem in pixels.
inline constexpr std::uint32_t MaxSignatureEmblemDimension = 1024;

/// Minimum EPUB body font size in points.
inline constexpr std::int32_t MinEpubFontSize = 10;
/// Maximum EPUB body font size in points.
inline constexpr std::int32_t MaxEpubFontSize = 20;
/// Maximum Unicode code points in the decoded custom stylesheet.
inline constexpr std::size_t MaxEpubCustomCssCharacters = 1000;

/// Maximum native annotations on one page.
inline constexpr std::size_t MaxAnnotationsPerPage = 2048;
/// Maximum native annotations across one document.
inline constexpr std::size_t MaxAnnotationsPerDocument = 32'768;
/// Maximum points in one annotation geometry.
inline constexpr std::size_t MaxAnnotationPoints = 4096;
/// Maximum quads in one text-markup annotation.
inline constexpr std::size_t MaxAnnotationQuads = 4096;
/// Maximum freehand ink paths in one annotation.
inline constexpr std::size_t MaxAnnotationInkPaths = 1024;
/// Maximum points in one annotation callout.
inline constexpr std::size_t MaxAnnotationCalloutPoints = 3;
/// Maximum total points across freehand ink paths.
inline constexpr std::size_t MaxAnnotationInkPoints = 32'768;
/// Maximum encoded size of a stamp image in bytes.
inline constexpr std::size_t MaxStampImageBytes = 4U * 1024U * 1024U;
/// Maximum width or height of a stamp image in pixels.
inline constexpr std::uint32_t MaxStampImageDimension = 1024;

} // namespace paperbox::limit
#endif // PAPERBOX_LIMITS_HPP
