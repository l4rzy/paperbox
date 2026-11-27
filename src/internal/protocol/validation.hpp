// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_INTERNAL_PROTOCOL_VALIDATION_HPP
#define PAPERBOX_INTERNAL_PROTOCOL_VALIDATION_HPP
#include "internal/model/export.hpp"
#include "internal/protocol/types.hpp"

#include <string_view>

namespace paperbox::internal::protocol {

/// Validates URI bounds and generation shape; the worker checks the active generation.
bool isValidResolveLinkRequest(const ResolveLinkRequest& request, std::string_view* reason = nullptr) noexcept;

/// Validates a descriptor transfer identifier before it reaches the FD channel.
bool isValidFileTransfer(const FileTransfer& transfer, std::string_view* reason = nullptr) noexcept;

/// Validates an annotation add request before document state is consulted.
bool isValidAnnotationAddRequest(const AnnotationAddRequest& request, std::string_view* reason = nullptr);

/// Validates an annotation modification request before handle lookup.
bool isValidAnnotationModifyRequest(const AnnotationModifyRequest& request, std::string_view* reason = nullptr);

/// Validates an annotation removal request before handle lookup.
bool isValidAnnotationRemoveRequest(const AnnotationRemoveRequest& request, std::string_view* reason = nullptr);

/// Validates request-level OCR inputs. Empty language means the worker default.
bool isValidOcrPageRequest(const OcrPageRequest& request, std::string_view* reason = nullptr) noexcept;

/// Validates request-level render geometry. Document and page-count state stay
/// in the worker's command service.
bool isValidRenderRequest(const RenderRequest& request, std::string_view* reason = nullptr) noexcept;

/// Validates request-level text extraction geometry.
bool isValidTextBoxesRequest(const TextBoxesRequest& request, std::string_view* reason = nullptr) noexcept;

/// Validates signing fields independent of the open document and backend.
bool isValidSignRequest(const SignRequest& request, std::string_view* reason = nullptr);

inline bool isValidExportRequest(const ExportRequest& request, std::string_view* reason = nullptr) noexcept
{
    if (!isValidExportOptions(request.options, reason))
        return false;
    const bool valid =
        request.output.transferId != 0 &&
        (request.asynchronous ? request.input.transferId != 0 && request.input.transferId != request.output.transferId
                              : request.input.transferId == 0);
    if (!valid && reason)
        *reason = "invalid export descriptor transfers";
    return valid;
}

} // namespace paperbox::internal::protocol

#endif // PAPERBOX_INTERNAL_PROTOCOL_VALIDATION_HPP
