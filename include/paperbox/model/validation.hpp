// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_MODEL_VALIDATION_HPP
#define PAPERBOX_MODEL_VALIDATION_HPP

#include <string_view>

#include <paperbox/model/types.hpp>

namespace paperbox::model {

/// Validates stored EPUB custom CSS in its encoded form: standard base64
/// syntax plus the stored byte cap. Empty input is valid and means no CSS.
bool isValidEpubCustomCssBase64(std::string_view encoded) noexcept;

/// Checks layer structure and bounds. Entry IDs must be contiguous within the document.
bool isValidLayersResponse(const LayersResponse& response) noexcept;

} // namespace paperbox::model

#endif // PAPERBOX_MODEL_VALIDATION_HPP
