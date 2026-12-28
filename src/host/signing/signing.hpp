// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "host/signing/signing_authorization.hpp"
#include "internal/protocol/types.hpp"
#include <chrono>
#include <optional>
#include <paperbox/signing_provider.hpp>

namespace paperbox::host {

/// Authorizes one callback and builds the reply, preserving the request ID/nonce.
/// nullopt means protocol/deadline failure: abort the exchange. Missing/throwing
/// providers produce a GenericError reply instead. Provider exception text is private.
std::optional<::paperbox::internal::protocol::SignReply>
createSignReply(SigningAuthorization& authorization,
                const ::paperbox::internal::protocol::SignInput& notification,
                SigningProvider provider,
                std::chrono::steady_clock::time_point deadline,
                std::string* error = nullptr);

} // namespace paperbox::host
