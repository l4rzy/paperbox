// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_SIGNING_PROVIDER_HPP
#define PAPERBOX_SIGNING_PROVIDER_HPP

#include <cstdint>
#include <functional>
#include <paperbox/model/types.hpp>
#include <string>
#include <vector>

namespace paperbox {

/// Detached CMS payload or failure returned by a signing provider.
struct CmsResult {
    /// Outcome of the signing operation.
    ::paperbox::model::SigningResult result = ::paperbox::model::SigningResult::GenericError;
    /// Human-readable failure details or signing diagnostics.
    std::string details;
    /// DER-encoded CMS signature when signing succeeds.
    std::vector<std::uint8_t> cms;
};

/// Owned by one signing operation until its exchange terminates. Runs on the I/O
/// thread without client locks: no client reentry, UI calls, or event delivery.
/// Providers must finish within the operation budget; arbitrary callback
/// code cannot be forcibly cancelled. Release captured secrets on final destruction.
using SigningProvider = std::function<CmsResult(const ::paperbox::model::SigningInput&)>;

} // namespace paperbox

#endif
