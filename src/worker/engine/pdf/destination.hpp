// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_WORKER_PDF_DESTINATION_HPP
#define PAPERBOX_WORKER_PDF_DESTINATION_HPP

#include "engine/constants.hpp"

#include <algorithm>
#include <cmath>

namespace paperbox::worker::engine {

/// Leaves space above a navigation target, without scrolling beyond the page top.
inline double normalizeDestinationY(double y, double heightPoints)
{
    return std::isfinite(heightPoints) && heightPoints > constant::DestinationTopMarginPoints
               ? std::max(0.0, y - constant::DestinationTopMarginPoints / heightPoints)
               : y;
}

} // namespace paperbox::worker::engine
#endif
