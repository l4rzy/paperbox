// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_HOST_REQUEST_TIMEOUT_HPP
#define PAPERBOX_HOST_REQUEST_TIMEOUT_HPP

#include "internal/protocol/types.hpp"
#include <type_traits>
#include <variant>

#include "internal/transport/common.hpp"
#include <paperbox/model/types.hpp>

namespace paperbox::host {

inline constexpr int PdfConversionTimeoutMs = 30'000;

/// Returns the response deadline in milliseconds for a worker request.
inline int requestTimeoutFor(const ::paperbox::internal::protocol::RequestPayload& payload)
{
    namespace timeout = ::paperbox::internal::ipc::timeout;
    return std::visit(
        [](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::RenderRequest>)
                return timeout::RenderMs;
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::OcrPageRequest> ||
                          std::is_same_v<T, ::paperbox::internal::protocol::OcrResultRequest>)
                return timeout::OcrMs;
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::OpenRequest>)
                // Boko conversion might take longer, thus longer wait time
                return value.documentType == ::paperbox::model::DocumentType::Kindle ? timeout::ExportMs
                                                                                     : timeout::GenericOpMs;
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::ExportRequest>) {
                if (value.asynchronous || value.options.profileId == model::ExportProfileId::Native)
                    return timeout::GenericOpMs;
                return value.options.profileId == model::ExportProfileId::Converted ? timeout::ExportMs
                                                                                    : PdfConversionTimeoutMs;
            }
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::SynopsisRequest>)
                return value.generateFallback ? 30'000 : timeout::GenericOpMs;
            if constexpr (std::is_same_v<T, ::paperbox::internal::protocol::SignRequest>)
                return timeout::SignMs;
            return timeout::GenericOpMs;
        },
        payload);
}

} // namespace paperbox::host

#endif
