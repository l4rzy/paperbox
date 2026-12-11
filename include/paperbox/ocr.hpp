// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// OCR resolution presets shared by callers and the cache.
namespace paperbox::ocr {

/// Resolution presets used by the OCR cache and application settings.
inline constexpr int FastDpi = 150;
/// Balanced OCR resolution preset.
inline constexpr int BalancedDpi = 225;
/// Accuracy-oriented OCR resolution preset.
inline constexpr int AccuracyDpi = 300;

} // namespace paperbox::ocr
