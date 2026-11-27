// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_NSS_HANDLES_HPP
#define PAPERBOX_NSS_HANDLES_HPP

#include <cert.h>
#include <keyhi.h>
#include <p12.h>
#include <pk11pub.h>
#include <secport.h>

#include <memory>

namespace paperbox::nss {

/// Releases an NSS certificate reference.
struct CertificateDeleter {
    void operator()(CERTCertificate* value) const { CERT_DestroyCertificate(value); }
};

/// Releases an NSS private-key reference.
struct PrivateKeyDeleter {
    void operator()(SECKEYPrivateKey* value) const { SECKEY_DestroyPrivateKey(value); }
};

/// Releases an NSS public-key reference.
struct PublicKeyDeleter {
    void operator()(SECKEYPublicKey* value) const { SECKEY_DestroyPublicKey(value); }
};

/// Releases an NSS subject-public-key-info object.
struct SubjectPublicKeyInfoDeleter {
    void operator()(CERTSubjectPublicKeyInfo* value) const { SECKEY_DestroySubjectPublicKeyInfo(value); }
};

/// Releases an NSS certificate-request object.
struct CertificateRequestDeleter {
    void operator()(CERTCertificateRequest* value) const { CERT_DestroyCertificateRequest(value); }
};

/// Releases an NSS validity object.
struct ValidityDeleter {
    void operator()(CERTValidity* value) const { CERT_DestroyValidity(value); }
};

/// Releases an NSS slot reference.
struct SlotDeleter {
    void operator()(PK11SlotInfo* value) const { PK11_FreeSlot(value); }
};

/// Releases an NSS certificate-list object.
struct CertificateListDeleter {
    void operator()(CERTCertList* value) const { CERT_DestroyCertList(value); }
};

/// Finishes an NSS PKCS#12 decoder during scope unwinding.
struct Pkcs12DecoderDeleter {
    void operator()(SEC_PKCS12DecoderContext* value) const { SEC_PKCS12DecoderFinish(value); }
};

/// Releases an NSS arena and its contents.
struct ArenaDeleter {
    void operator()(PLArenaPool* value) const { PORT_FreeArena(value, PR_TRUE); }
};

/// The handle aliases below adopt owned NSS references and release them at scope exit.
using NssCertificate = std::unique_ptr<CERTCertificate, CertificateDeleter>;
using NssPrivateKey = std::unique_ptr<SECKEYPrivateKey, PrivateKeyDeleter>;
using NssPublicKey = std::unique_ptr<SECKEYPublicKey, PublicKeyDeleter>;
using NssSubjectPublicKeyInfo = std::unique_ptr<CERTSubjectPublicKeyInfo, SubjectPublicKeyInfoDeleter>;
using NssCertificateRequest = std::unique_ptr<CERTCertificateRequest, CertificateRequestDeleter>;
using NssValidity = std::unique_ptr<CERTValidity, ValidityDeleter>;
using NssSlot = std::unique_ptr<PK11SlotInfo, SlotDeleter>;
using NssCertificateList = std::unique_ptr<CERTCertList, CertificateListDeleter>;
using NssPkcs12Decoder = std::unique_ptr<SEC_PKCS12DecoderContext, Pkcs12DecoderDeleter>;
using NssArena = std::unique_ptr<PLArenaPool, ArenaDeleter>;

/// Deletes persistent private and public key objects; the handles are consumed on
/// all paths because the PKCS #11 delete calls also destroy the key objects.
/// Returns false when any deletion fails so callers can report the partial rollback.
[[nodiscard]]
inline bool deleteTokenKeypair(NssPrivateKey priv, NssPublicKey pub)
{
    bool deletedPrivate = true;
    bool deletedPublic = true;
    if (priv)
        deletedPrivate = PK11_DeleteTokenPrivateKey(priv.release(), PR_TRUE) == SECSuccess;
    if (pub)
        deletedPublic = PK11_DeleteTokenPublicKey(pub.release()) == SECSuccess;
    return deletedPrivate && deletedPublic;
}

} // namespace paperbox::nss

#endif // PAPERBOX_NSS_HANDLES_HPP
