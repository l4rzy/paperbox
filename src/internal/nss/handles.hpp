// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_INTERNAL_NSS_HANDLES_HPP
#define PAPERBOX_INTERNAL_NSS_HANDLES_HPP

#include <paperbox/nss/handles.hpp>

#include <cms.h>
#include <string>

namespace paperbox::nss {

/// Releases an NSS CMS message.
struct CmsMessageDeleter {
    void operator()(NSSCMSMessage* value) const { NSS_CMSMessage_Destroy(value); }
};

/// Destroys an NSS digest context and its sensitive state.
struct HashContextDeleter {
    void operator()(PK11Context* value) const { PK11_DestroyContext(value, PR_TRUE); }
};

/// Cancels an unfinished NSS CMS encoder.
struct CmsEncoderDeleter {
    void operator()(NSSCMSEncoderContext* value) const { NSS_CMSEncoder_Cancel(value); }
};

using NssCmsMessage = std::unique_ptr<NSSCMSMessage, CmsMessageDeleter>;
using NssHashContext = std::unique_ptr<PK11Context, HashContextDeleter>;
using NssCmsEncoder = std::unique_ptr<NSSCMSEncoderContext, CmsEncoderDeleter>;

/// Copies an NSS-allocated string and releases it with the NSS allocator.
[[nodiscard]]
inline std::string takeNssString(char* value)
{
    if (!value)
        return { };
    std::string result = value;
    PORT_Free(value);
    return result;
}

/// Applies an NSS name extractor and returns an owned standard string.
template <typename Extractor> [[nodiscard]] std::string extractNssString(CERTName& name, Extractor extractor)
{
    return takeNssString(extractor(&name));
}

/// Reports whether the certificate subject and issuer names match.
[[nodiscard]]
inline bool isSelfSigned(const CERTCertificate* certificate)
{
    return certificate && CERT_CompareName(&certificate->subject, &certificate->issuer) == SECEqual;
}

/// Finds a certificate by nickname and returns an owned NSS reference.
[[nodiscard]]
inline NssCertificate findCertificateByNickname(CERTCertDBHandle* certdb, const std::string& nickname)
{
    if (!certdb || nickname.empty() || nickname.contains('\0'))
        return NssCertificate(nullptr);
    return NssCertificate(CERT_FindCertByNickname(certdb, nickname.c_str()));
}

} // namespace paperbox::nss

#endif // PAPERBOX_INTERNAL_NSS_HANDLES_HPP
