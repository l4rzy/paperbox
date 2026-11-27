// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_NSS_INTERNAL_HPP
#define PAPERBOX_NSS_INTERNAL_HPP

#include <cert.h>
#include <secoidt.h>
#include <paperbox/nss.hpp>

namespace paperbox::nss::detail {

inline constexpr SECCertUsage PdfCmsCertUsage = certUsageEmailSigner;
inline constexpr SECCertificateUsage PdfCertificateVerificationUsage = certificateUsageEmailSigner;

std::vector<model::Certificate> listSigningCertificates();

/// Verify fields against a borrowed regular file descriptor without moving its position.
void validateDetachedPdfSignatures(std::vector<model::SignatureField*> fields, int fd, bool checkOcsp);

} // namespace paperbox::nss::detail

#endif
