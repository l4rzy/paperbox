// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_MODEL_GEOMETRY_HPP
#define PAPERBOX_MODEL_GEOMETRY_HPP

#include <algorithm>

#include <paperbox/model/types.hpp>

namespace paperbox::model {

/// Converts a normalized top-left page point to PDF user-space points
/// (bottom-left origin, Y up) for a page of the given point extents.
/// The same conversion applies to XFDF. Coordinates outside the page are preserved.
[[nodiscard]] inline Point normalizedToUserSpace(const Point& value, double pageWidthPoints,
                                                 double pageHeightPoints) noexcept
{
    return {value.x * pageWidthPoints, (1.0 - value.y) * pageHeightPoints};
}

/// Converts a PDF user-space point (bottom-left origin, Y up) to a normalized
/// top-left page point clamped to [0, 1]. A non-positive page extent yields a
/// zero coordinate rather than an infinity.
[[nodiscard]] inline Point userSpaceToNormalized(const Point& value, double pageWidthPoints,
                                                 double pageHeightPoints) noexcept
{
    const double x = pageWidthPoints > 0 ? value.x / pageWidthPoints : 0.0;
    const double y = pageHeightPoints > 0 ? 1.0 - value.y / pageHeightPoints : 0.0;
    const auto clamp01 = [](double component) noexcept { return std::clamp(component, 0.0, 1.0); };
    return {clamp01(x), clamp01(y)};
}

} // namespace paperbox::model

#endif // PAPERBOX_MODEL_GEOMETRY_HPP
