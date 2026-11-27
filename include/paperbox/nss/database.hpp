// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_NSS_DATABASE_HPP
#define PAPERBOX_NSS_DATABASE_HPP

#include <certt.h>
#include <mutex>
#include <paperbox/model/types.hpp>
#include <prerror.h>
#include <string>

namespace paperbox::nss {

/// Serializes direct NSS database operations with Paperbox's signing and
/// verification. Release the lock before calling the high-level NSS API.
[[nodiscard]] std::mutex& nssMutex();

/// Formats a captured NSS or NSPR error code.
[[nodiscard]] std::string nssErrorMessage(PRErrorCode error);

/// Copies a borrowed NSS certificate into the Paperbox model. The caller retains the NSS reference.
[[nodiscard]] model::Certificate describeCertificate(CERTCertificate* certificate);

} // namespace paperbox::nss

#endif // PAPERBOX_NSS_DATABASE_HPP
