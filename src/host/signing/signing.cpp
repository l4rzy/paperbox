// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/signing/signing.hpp"
#include "internal/protocol/types.hpp"

#include <utility>

namespace paperbox::host {

std::optional<::paperbox::internal::protocol::SignReply>
createSignReply(SigningAuthorization& authorization,
                const ::paperbox::internal::protocol::SignInput& notification,
                SigningProvider provider,
                std::chrono::steady_clock::time_point deadline,
                std::string* error)
{
    const auto fail = [&](const char* message) -> std::optional<::paperbox::internal::protocol::SignReply> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    if (!authorization.accept(notification))
        return fail("unauthorized signing notification");
    if (std::chrono::steady_clock::now() >= deadline)
        return fail("signing provider timed out");
    CmsResult result;
    if (provider) {
        try {
            result = provider(notification.input);
        } catch (...) {
            result = { ::paperbox::model::SigningResult::GenericError, "signing provider failed", { } };
        }
    } else {
        result.details = "signing provider unavailable";
    }
    if (std::chrono::steady_clock::now() >= deadline)
        return fail("signing provider timed out");
    if (result.result != ::paperbox::model::SigningResult::Success)
        result.cms.clear();
    return ::paperbox::internal::protocol::SignReply { notification.jobId, notification.nonce, std::move(result) };
}

} // namespace paperbox::host
