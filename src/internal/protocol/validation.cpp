// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal/protocol/validation.hpp"
#include "internal/model/limits.hpp"
#include "internal/model/validation_helpers.hpp"

#include <limits>

namespace paperbox::internal::protocol {

using ::paperbox::model::detail::failWith;
using ::paperbox::model::detail::isValidHandle;
using ::paperbox::model::detail::isValidText;

bool isValidFileTransfer(const FileTransfer& transfer, std::string_view* reason) noexcept
{
    return transfer.transferId != 0 || failWith("file transfer identifier is zero", reason);
}

bool isValidResolveLinkRequest(const ResolveLinkRequest& request, std::string_view* reason) noexcept
{
    if (request.generation == 0 || request.uri.empty() || request.uri.size() > ::paperbox::limit::MaxLinkStringBytes ||
        request.uri.find('\0') != std::string::npos) {
        if (reason)
            *reason = "invalid named destination";
        return false;
    }
    return true;
}

bool isValidRenderRequest(const RenderRequest& request, std::string_view* reason) noexcept
{
    if (request.includeLinks && request.generation == 0)
        return failWith("render link generation is zero", reason);
    if (request.page < 0)
        return failWith("render page index is negative", reason);
    // Tiled canvases are fitted to the engine limit before rendering. Leave
    // room for the inclusive edge below; only the tile becomes an allocation.
    const bool validDimensions = request.tile ? request.width > 0 && request.height > 0 &&
                                                    request.width < std::numeric_limits<int>::max() &&
                                                    request.height < std::numeric_limits<int>::max()
                                              : isValidRenderDimensions(request.width, request.height, false);
    if (!validDimensions)
        return failWith("render dimensions are invalid", reason);
    if (request.tile) {
        const auto& tile = *request.tile;
        // Inclusive UI rectangles may include one pixel beyond the page edge.
        // Engine tiles remain strictly in bounds; the command adapter clips them.
        if (tile.x >= request.width || tile.y >= request.height ||
            !isValidRenderTile(request.width + 1, request.height + 1, tile.x, tile.y, tile.width, tile.height))
            return failWith("render tile is outside the image", reason);
    }
    return true;
}

bool isValidTextBoxesRequest(const TextBoxesRequest& request, std::string_view* reason) noexcept
{
    if (request.page < 0)
        return failWith("text-box page index is negative", reason);
    return isValidDpi(request.dpiX, request.dpiY) || failWith("text-box DPI is invalid", reason);
}

bool isValidOcrPageRequest(const OcrPageRequest& request, std::string_view* reason) noexcept
{
    if (!isValidFileTransfer(request.file, reason))
        return false;
    if (request.page < 0)
        return failWith("OCR page index is negative", reason);
    if (!isValidOcrDpi(static_cast<float>(request.dpi)))
        return failWith("OCR DPI is invalid", reason);
    return isValidText(request.language, "OCR language exceeds limit", "OCR language contains invalid UTF-8",
                       "OCR language contains embedded NUL", reason);
}

bool isValidAnnotationAddRequest(const AnnotationAddRequest& request, std::string_view* reason)
{
    if (request.page < 0)
        return failWith("annotation page index is negative", reason);
    return isValidAnnotation(request.annotation, reason);
}

bool isValidAnnotationModifyRequest(const AnnotationModifyRequest& request, std::string_view* reason)
{
    if (request.mutation.page < 0)
        return failWith("annotation page index is negative", reason);
    if (!isValidHandle(request.mutation.handle.value, "annotation handle is empty or too large", reason))
        return false;
    return isValidAnnotation(request.mutation.annotation, reason);
}

bool isValidAnnotationRemoveRequest(const AnnotationRemoveRequest& request, std::string_view* reason)
{
    if (request.page < 0)
        return failWith("annotation page index is negative", reason);
    return isValidHandle(request.handle.value, "annotation handle is empty or too large", reason);
}

bool isValidSignRequest(const SignRequest& request, std::string_view* reason)
{
    return isValidFileTransfer(request.file, reason) && isValidSignOptions(request.options, reason);
}
} // namespace paperbox::internal::protocol
