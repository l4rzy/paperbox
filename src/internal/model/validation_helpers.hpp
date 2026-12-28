// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <paperbox/model/validation.hpp>
#include <span>
#include <string_view>

namespace paperbox::model {

/// Validates page dimensions against the regular or tiled render limit.
/// Both dimensions must be positive and within the selected limit.
bool isValidRenderDimensions(int width, int height, bool tiled) noexcept;

/// Validates that a tile is a positive, in-bounds rectangle within an image.
bool isValidRenderTile(int imageWidth, int imageHeight, int tileX, int tileY, int tileWidth, int tileHeight) noexcept;

/// Validates finite, positive horizontal and vertical render resolution.
bool isValidDpi(double dpiX, double dpiY) noexcept;

/// Validates OCR resolution against the supported DPI range (see ::paperbox::limit::MinDpi/MaxDpi).
bool isValidOcrDpi(float dpi) noexcept;

/// Validates optional link metadata independently from the surrounding image.
bool isValidRenderLinks(const RenderLinks& links) noexcept;
/// Applies the same geometry and resource bounds to asynchronous page links.
bool isValidLinks(std::span<const Link> links) noexcept;

/// Validates worker rendering and EPUB layout settings before they are applied.
bool isValidDocumentSettings(const DocumentSettings& settings, std::string_view* reason = nullptr) noexcept;

/// Reports whether a string contains only well-formed Unicode UTF-8 sequences.
bool isValidUtf8(std::string_view str) noexcept;

/// Counts non-continuation bytes, which represent code points in valid UTF-8.
std::size_t utf8CodepointCount(std::string_view str) noexcept;

/// Validates standard base64 syntax: 4-byte alignment, the standard alphabet
/// (A-Z, a-z, 0-9, +, /), and '=' padding only in the last two positions
/// (padding itself is optional). Empty input is valid.
bool isValidBase64(std::string_view encoded) noexcept;

/// Reports whether a string is safe to pass to NUL-terminated APIs.
bool hasNoEmbeddedNul(std::string_view str) noexcept;

/// Validates a rectangle expressed as finite coordinates normalized to [0, 1].
bool isValidNormalizedRect(const NormalizedRect& rect) noexcept;

/// Validates annotation strings, geometry collections, and extension data.
/// On failure, optionally stores a stable diagnostic in `reason`.
bool isValidAnnotation(const Annotation& annotation, std::string_view* reason = nullptr);

/// Validates a form field's identity, geometry, text, choices, and selections.
/// On failure, optionally stores a stable diagnostic in `reason`.
bool isValidFormField(const FormField& field, std::string_view* reason = nullptr);

/// Validates one form value and its type-specific limits.
/// On failure, optionally stores a stable diagnostic in `reason`.
bool isValidFormValue(const FormValue& value, std::string_view* reason = nullptr);

/// Validates a form update handle and the value assigned to it.
/// On failure, optionally stores a stable diagnostic in `reason`.
bool isValidFormUpdateRequest(const FormUpdateRequest& request, std::string_view* reason = nullptr);

/// Validates the handle carried by a form reset request.
/// On failure, optionally stores a stable diagnostic in `reason`.
bool isValidFormResetRequest(const FormResetRequest& request, std::string_view* reason = nullptr);

/// Validates the handle carried by a JavaScript push-button click request.
bool isValidFormButtonClickRequest(const FormButtonClickRequest& request, std::string_view* reason = nullptr);

/// Checks byte limits, PNG/IHDR identity, and dimensions before decoding.
/// Empty data means no custom emblem. Image decoding stays in the worker.
bool isValidSignatureEmblemImage(std::span<const std::uint8_t> png, std::string_view* reason = nullptr);

/// Validates signing options independently from their descriptor transfer.
bool isValidSignOptions(const SignOptions& options, std::string_view* reason);

namespace detail {

bool failWith(std::string_view value, std::string_view* reason) noexcept;
bool isValidText(std::string_view value,
                 std::string_view tooLargeMessage,
                 std::string_view invalidUtf8Message,
                 std::string_view embeddedNulMessage,
                 std::string_view* reason) noexcept;
bool isValidHandle(std::string_view handle,
                   std::string_view field,
                   std::string_view* reason,
                   std::string_view encodingMessage = { }) noexcept;

} // namespace detail

} // namespace paperbox::model
