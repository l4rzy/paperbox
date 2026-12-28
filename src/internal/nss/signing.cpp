// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "handles.hpp"
#include "internal.hpp"
#include <paperbox/nss/database.hpp>

#include <algorithm>
#include <array>
#include <cms.h>
#include <memory>
#include <pk11pub.h>
#include <prerror.h>
#include <prtime.h>
#include <string.h>

namespace paperbox::nss {

using namespace model;

namespace {

class Secret {
public:
    explicit Secret(std::string_view password)
    {
        // Reserve room for the terminator before searching or copying the view.
        if (password.size() >= m_bytes.max_size() || password.contains('\0'))
            return;
        m_bytes.resize(password.size() + 1);
        std::ranges::copy(password, m_bytes.begin());
    }

    ~Secret()
    {
        if (!m_bytes.empty())
            explicit_bzero(m_bytes.data(), m_bytes.size());
    }

    Secret(const Secret&) = delete;
    Secret& operator=(const Secret&) = delete;

    const char* data() const { return m_bytes.empty() ? nullptr : m_bytes.data(); }

private:
    std::vector<char> m_bytes;
};

bool authenticateSigningKey(CERTCertificate* cert, const char* password)
{
    // NSS may already have an authenticated slot. Otherwise authenticate with
    // the supplied password.
    if (!cert || !password)
        return false;
    NssPrivateKey key(PK11_FindKeyByAnyCert(cert, nullptr));
    if (!key)
        return false;
    NssSlot slot(PK11_GetSlotFromPrivateKey(key.get()));
    if (!slot)
        return false;
    bool authenticated = PK11_IsLoggedIn(slot.get(), nullptr);
    if (!authenticated) {
        authenticated = *password == 0 ? PK11_Authenticate(slot.get(), PR_TRUE, nullptr) == SECSuccess
                                       : PK11_CheckUserPassword(slot.get(), password) == SECSuccess;
    }
    return authenticated;
}

CmsResult signingFailure(const char* operation)
{
    // NSS stores the detailed failure in thread-local state; capture it before
    // another NSS call replaces the error code.
    const PRErrorCode error = PR_GetError();
    return { SigningResult::GenericError, std::string(operation) + ": " + nssErrorMessage(error), { } };
}

CmsResult createDetachedCmsFromDigest(const std::string& certNickname,
                                      const char* password,
                                      const std::array<std::uint8_t, 32>& digest)
{
    // Build a detached CMS object around a caller-computed digest. The RAII
    // wrappers below release NSS objects on every construction failure.
    if (initializeNss() != RuntimeMode::ReadWrite)
        return { SigningResult::GenericError, "A writable NSS certificate database is unavailable", { } };
    const std::lock_guard lock(nssMutex());
    CERTCertDBHandle* certdb = CERT_GetDefaultCertDB();
    if (!certdb)
        return { SigningResult::GenericError, "NSS certificate database is unavailable", { } };
    NssCertificate cert = findCertificateByNickname(certdb, certNickname);
    if (!cert)
        return { SigningResult::KeyMissing, "Signing certificate was not found", { } };
    if (!authenticateSigningKey(cert.get(), password))
        return { SigningResult::BadPassphrase, "Signing key authentication failed", { } };
    auto digestCopy = digest;
    // NSS consumes this temporary SECItem during message construction; keep
    // the copied digest alive for the complete operation.
    SECItem digestItem { siBuffer, digestCopy.data(), static_cast<unsigned int>(digestCopy.size()) };
    NssCmsMessage message(NSS_CMSMessage_Create(nullptr));
    if (!message)
        return signingFailure("Could not create CMS message");
    NSSCMSSignedData* signedData = NSS_CMSSignedData_Create(message.get());
    if (!signedData)
        return signingFailure("Could not create CMS signed-data content");
    NSSCMSContentInfo* content = NSS_CMSMessage_GetContentInfo(message.get());
    if (!content)
        return signingFailure("Could not get CMS content info");
    if (NSS_CMSContentInfo_SetContent_SignedData(message.get(), content, signedData) != SECSuccess)
        return signingFailure("Could not attach CMS signed-data content");
    content = NSS_CMSSignedData_GetContentInfo(signedData);
    if (!content)
        return signingFailure("Could not get CMS signed-data content info");
    if (NSS_CMSContentInfo_SetContent_Data(message.get(), content, nullptr, PR_TRUE) != SECSuccess)
        return signingFailure("Could not configure CMS detached content");
    NSSCMSSignerInfo* signer = NSS_CMSSignerInfo_Create(message.get(), cert.get(), SEC_OID_SHA256);
    if (!signer)
        return signingFailure("Could not create CMS signer information");
    // NSS's bare-digest path emits raw ECDSA r||s instead of CMS DER.
    // Signed attributes use its DER-encoding path and bind the content digest.
    if (SECOID_GetAlgorithmTag(&cert->subjectPublicKeyInfo.algorithm) == SEC_OID_ANSIX962_EC_PUBLIC_KEY
        && NSS_CMSSignerInfo_AddSigningTime(signer, PR_Now()) != SECSuccess)
        return signingFailure("Could not add CMS signing attributes");
    if (NSS_CMSSignerInfo_IncludeCerts(signer, NSSCMSCM_CertChain, detail::PdfCmsCertUsage) != SECSuccess)
        return signingFailure("Could not include CMS certificate chain");
    if (NSS_CMSSignedData_AddSignerInfo(signedData, signer) != SECSuccess)
        return signingFailure("Could not add CMS signer information");
    if (NSS_CMSSignedData_SetDigestValue(signedData, SEC_OID_SHA256, &digestItem) != SECSuccess)
        return signingFailure("Could not set CMS digest value");
    SECItem encoded { siBuffer, nullptr, 0 };
    NssArena arena(PORT_NewArena(16384));
    if (!arena)
        return signingFailure("Could not allocate CMS encoder arena");
    NssCmsEncoder encoder(NSS_CMSEncoder_Start(
        message.get(), nullptr, nullptr, &encoded, arena.get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr));
    if (!encoder)
        return signingFailure("Could not start CMS encoder");
    const SECStatus finishStatus = NSS_CMSEncoder_Finish(encoder.get());
    encoder.release();
    if (finishStatus != SECSuccess)
        return signingFailure("Could not finish CMS encoder");
    if (!encoded.data || !encoded.len)
        return signingFailure("CMS encoder produced no output");
    return { SigningResult::Success, { }, { encoded.data, encoded.data + encoded.len } };
}

} // namespace

SigningProvider makeSigningProvider(std::string_view password)
{
    return [secret = std::make_shared<Secret>(password)](const SigningInput& input) {
        return createDetachedCmsFromDigest(input.certificateNickname, secret->data(), input.digest);
    };
}

bool checkSigningCertificatePassword(const std::string& certNickname, std::string_view password)
{
    if (initializeNss() != RuntimeMode::ReadWrite || certNickname.empty())
        return false;
    const std::lock_guard lock(nssMutex());
    CERTCertDBHandle* certdb = CERT_GetDefaultCertDB();
    NssCertificate cert = findCertificateByNickname(certdb, certNickname);
    return authenticateSigningKey(cert.get(), Secret(password).data());
}

std::vector<Certificate> signingCertificates()
{
    // Return copied model data, never NSS-owned certificate handles.
    if (initializeNss() != RuntimeMode::ReadWrite)
        return { };
    const std::lock_guard lock(nssMutex());
    return detail::listSigningCertificates();
}

std::string signingCertificateCommonName(const std::string& certNickname)
{
    // Prefer the readable Common Name, but retain a useful identity when a
    // certificate has only a subject DN or an incomplete subject.
    if (initializeNss() != RuntimeMode::ReadWrite || certNickname.empty())
        return { };
    const std::lock_guard lock(nssMutex());
    CERTCertDBHandle* certdb = CERT_GetDefaultCertDB();
    NssCertificate cert = findCertificateByNickname(certdb, certNickname);
    if (!cert)
        return { };
    auto commonName = extractNssString(cert->subject, CERT_GetCommonName);
    if (!commonName.empty())
        return commonName;
    auto asciiDn = extractNssString(cert->subject, CERT_NameToAscii);
    if (!asciiDn.empty())
        return asciiDn;
    return certNickname;
}

} // namespace paperbox::nss
