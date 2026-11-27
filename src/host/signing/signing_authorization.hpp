// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_HOST_SIGNING_AUTHORIZATION_HPP
#define PAPERBOX_HOST_SIGNING_AUTHORIZATION_HPP

#include "internal/protocol/types.hpp"

namespace paperbox::host {

/// Authorizes one CMS callback for the active request; used serially by its session owner.
struct SigningAuthorization {
    std::uint64_t requestId = 0;
    std::string certificateNickname;
    bool consumed = false;

    bool accept(const ::paperbox::internal::protocol::SignInput& notification)
    {
        if (requestId == 0 || consumed || notification.jobId != requestId ||
            notification.input.certificateNickname != certificateNickname)
            return false;
        consumed = true;
        return true;
    }
};

} // namespace paperbox::host

#endif // PAPERBOX_HOST_SIGNING_AUTHORIZATION_HPP
