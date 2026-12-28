// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <mupdf/fitz.h>
#include <paperbox/model/types.hpp>

namespace paperbox::worker::engine {

// Recolors vector marks and processes images during viewing, preserving alpha and masks.
// Keeps a reference to target; the caller retains ownership of its reference.
fz_device* newThemeDevice(fz_context* context,
                          fz_device* target,
                          fz_matrix transform,
                          fz_irect bounds,
                          const fz_cookie* cookie,
                          ::paperbox::model::DocumentTheme theme,
                          bool recolorVectors = true);

} // namespace paperbox::worker::engine
