// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <paperbox/limits.hpp>

namespace paperbox::limit {

inline constexpr std::size_t MaxTextBytes = 1024U * 1024U;

/// Bound on an ordered export page selection.
inline constexpr std::size_t MaxExportPages = (32U * 1024U * 1024U) / sizeof(std::int32_t);

// --- Rendering & Geometry Limits ---
inline constexpr int MaxRenderDimension = 16'384;

// --- Resolution Limits ---
/// Minimum DPI accepted for render and OCR requests (MuPDF default resolution).
inline constexpr double MinDpi = 72.0;

/// Maximum DPI accepted for render and OCR requests.
inline constexpr double MaxDpi = 600.0;

// --- Signature Emblem Limits ---
inline constexpr std::size_t MaxSignatureEmblemBytes = 1024U * 1024U;

// --- EPUB / Content Limits ---
inline constexpr std::size_t MaxEpubCustomCssBase64Bytes = 8192;

// --- Extracted Document Metadata Limits ---
inline constexpr std::size_t MaxAggregateMetadataBytes = 32U * 1024U * 1024U;
inline constexpr std::size_t MaxPageLinks = 100'000;
inline constexpr std::size_t MaxLinkStringBytes = 64U * 1024U;

// --- Annotation Metadata Extension Limits ---
inline constexpr std::size_t MaxAnnotationExtensionDepth = 8;
inline constexpr std::size_t MaxAnnotationExtensionEntries = 2048;

// --- PDF Layer UI Limits ---
inline constexpr std::size_t MaxLayerEntries = 8192;
inline constexpr std::int32_t MaxLayerDepth = 32;
inline constexpr std::size_t MaxLayerNameBytes = 2048;
inline constexpr std::size_t MaxLayerTextBytes = 256 * 1024;

// --- Form Fields Limits ---
// Generous bounds for ordinary interactive forms; counts include repeated widgets
// and the document text budget includes every copied name, value, and option,
// plus choice/export string objects (including empty options).
inline constexpr std::size_t MaxPageFormFields = 512;
inline constexpr std::size_t MaxOpenFormFields = 32'768;
inline constexpr std::size_t MaxFormFieldStringBytes = 64 * 1024;
inline constexpr std::size_t MaxFormFormatHintBytes = 128;
inline constexpr std::size_t MaxAggregateFormTextBytes = 4 * 1024 * 1024;
inline constexpr std::size_t MaxFormChoices = 2048;
inline constexpr std::size_t MaxFormSelectedIndices = 256;
inline constexpr std::size_t MaxHandleBytes = 128;
inline constexpr std::size_t MaxFormFieldHandleBytes = MaxHandleBytes;
inline constexpr std::size_t MaxFormNameBytes = 1024;

} // namespace paperbox::limit
