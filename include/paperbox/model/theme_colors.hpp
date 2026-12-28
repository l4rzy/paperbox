// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <paperbox/model/types.hpp>

/// Viewing-palette colors and channel helpers.
namespace paperbox::model::theme_color {

/// Default theme background.
inline constexpr std::uint32_t DefaultBackground = 0xFFFFFF;
/// Twilight theme background.
inline constexpr std::uint32_t TwilightBackground = 0xD0CAB8;
/// Twilight theme foreground.
inline constexpr std::uint32_t TwilightForeground = 0x000000;
/// Dusk theme background.
inline constexpr std::uint32_t DuskBackground = 0x303134;
/// Dark theme background.
inline constexpr std::uint32_t DarkBackground = 0x202124;
/// Dark theme foreground.
inline constexpr std::uint32_t DarkForeground = 0xDADCE0;

/// Returns the palette's default background as 0xRRGGBB.
constexpr std::uint32_t getBackground(DocumentTheme theme) noexcept
{
    switch (theme) {
    case DocumentTheme::Twilight:
        return TwilightBackground;
    case DocumentTheme::Dusk:
        return DuskBackground;
    case DocumentTheme::Dark:
        return DarkBackground;
    default:
        return DefaultBackground;
    }
}

/// Returns red, green, and blue channels in that order, each in [0, 255].
constexpr std::array<int, 3> splitRgb(std::uint32_t color) noexcept
{
    return { int((color >> 16) & 0xFF), int((color >> 8) & 0xFF), int(color & 0xFF) };
}

} // namespace paperbox::model::theme_color
