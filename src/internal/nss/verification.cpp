// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "handles.hpp"
#include "internal.hpp"
#include "internal/logging/logging.hpp"
#include <paperbox/client.hpp>
#include <paperbox/nss/database.hpp>

#include <cert.h>
#include <certdb.h>
#include <cms.h>
#include <ocsp.h>
#include <pk11pub.h>
#include <prerror.h>
#include <prtime.h>
#include <secerr.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <limits>
#include <sys/stat.h>

#include <unistd.h>

namespace paperbox::nss {

using namespace ::paperbox::model;

namespace {

// =============================================================================
// CMS Parsing & Signer Certificate Lookup
// =============================================================================

struct ParsedCmsContext {
    NssCmsMessage cmsg;
    NSSCMSSignedData* signedData = nullptr;
    NSSCMSSignerInfo* signerInfo = nullptr;

    static ParsedCmsContext parse(unsigned char* signature, size_t len)
    {
        // Parse into an RAII-owned CMS message and retain only pointers whose
        // lifetime is covered by cmsg. Callers must keep this context alive
        // through verification.
        ParsedCmsContext res;
        if (!signature || len == 0 || len > std::numeric_limits<unsigned int>::max())
            return res;
        if (initializeNss() == RuntimeMode::Unavailable)
            return res;

        SECItem sigItem = { siBuffer, signature, static_cast<unsigned int>(len) };
        res.cmsg.reset(NSS_CMSMessage_CreateFromDER(&sigItem, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr));
        if (!res.cmsg)
            return res;

        NSSCMSContentInfo* cinfo = NSS_CMSMessage_GetContentInfo(res.cmsg.get());
        if (!cinfo || NSS_CMSContentInfo_GetContentTypeTag(cinfo) != SEC_OID_PKCS7_SIGNED_DATA) {
            return res;
        }

        res.signedData = static_cast<NSSCMSSignedData*>(NSS_CMSContentInfo_GetContent(cinfo));
        if (!res.signedData)
            return res;

        res.signerInfo = NSS_CMSSignedData_GetSignerInfo(res.signedData, 0);
        return res;
    }

    explicit operator bool() const { return signerInfo != nullptr; }
};

// Make CMS-provided certificates available to NSS only for this verification
// operation. Temporary certificates are not written to the user's DB.
NssCertificate
loadCmsSignerCertificate(NSSCMSSignedData* signedData, NSSCMSSignerInfo* signerInfo, CERTCertDBHandle* certdb)
{
    NssCertificate result;
    if (!signedData || !certdb)
        return result;

    if (NSS_CMSSignedData_ImportCerts(signedData, certdb, detail::PdfCmsCertUsage, PR_FALSE) != SECSuccess) {
        PAPERBOX_LOG(warning,
                     "paperbox::nss",
                     std::string("could not import certificates embedded in PDF signature error=")
                         + std::to_string(PR_GetError()));
        return result;
    }

    if (!signerInfo)
        return result;
    // The returned certificate is owned by the signer info and released with the
    // CMS message, so duplicate it to hold an independent caller-owned reference.
    CERTCertificate* signer = NSS_CMSSignerInfo_GetSigningCertificate(signerInfo, certdb);
    if (signer)
        result.reset(CERT_DupCertificate(signer));
    else
        PAPERBOX_LOG(warning,
                     "paperbox::nss",
                     std::string("could not resolve PDF signature signer certificate error=")
                         + std::to_string(PR_GetError()));
    return result;
}

// =============================================================================
// Certificate Trust & Validation Time
// =============================================================================

bool isTrustedForEmailSigning(const CERTCertificate* certificate)
{
    // Email-signing trust is the relevant NSS trust bit for PDF signatures;
    // CA trust alone does not make an end-entity signer trusted here.
    CERTCertTrust trust { };
    if (!certificate || CERT_GetCertTrust(certificate, &trust) != SECSuccess)
        return false;
    return (trust.emailFlags & (CERTDB_TRUSTED | CERTDB_TRUSTED_CA)) != 0;
}

// NSS attaches OCSP checking to the shared certificate database. Limit the
// override to chain verification and restore the previous enabled state under
// the same mutex used by certificate database operations.
class OcspScope {
public:
    OcspScope(CERTCertDBHandle* certdb, bool enabled)
        : m_lock(nssMutex())
        , m_certdb(certdb)
    {
        if (!m_certdb)
            return;
        // A successful disable means checking was previously enabled. NSS has
        // no public getter; disabling an already-disabled checker is safe.
        m_restoreEnabled = CERT_DisableOCSPChecking(m_certdb) == SECSuccess;
        if (enabled)
            CERT_EnableOCSPChecking(m_certdb);
    }

    ~OcspScope()
    {
        if (!m_certdb)
            return;
        if (m_restoreEnabled)
            CERT_EnableOCSPChecking(m_certdb);
        else
            CERT_DisableOCSPChecking(m_certdb);
    }

    OcspScope(const OcspScope&) = delete;
    OcspScope& operator=(const OcspScope&) = delete;

private:
    std::lock_guard<std::mutex> m_lock;
    CERTCertDBHandle* m_certdb = nullptr;
    bool m_restoreEnabled = false;
};

CertificateStatus
certificateStatusAt(CERTCertDBHandle* certdb, CERTCertificate* certificate, PRTime validationTime, bool checkOcsp)
{
    // Report time validity separately from chain trust so callers can explain
    // expired, revoked, self-signed, and unknown-issuer certificates distinctly.
    if (!certificate)
        return CertificateStatus::UnknownIssuer;
    switch (CERT_CheckCertValidTimes(certificate, validationTime, PR_FALSE)) {
    case secCertTimeExpired:
        return CertificateStatus::Expired;
    case secCertTimeNotValidYet:
        return CertificateStatus::UnknownIssuer;
    default:
        break;
    }
    // NSS 3.126 can recurse indefinitely while building a chain for some
    // self-signed CMS certificates. A self-signed certificate has no issuer
    // chain to validate; use its explicit email-signing trust state instead.
    if (isSelfSigned(certificate))
        return isTrustedForEmailSigning(certificate) ? CertificateStatus::Trusted : CertificateStatus::UntrustedIssuer;
    const OcspScope ocsp(certdb, checkOcsp);
    SECCertificateUsage returnedUsages = 0;
    if (certdb
        && CERT_VerifyCertificate(certdb,
                                  certificate,
                                  PR_TRUE,
                                  detail::PdfCertificateVerificationUsage,
                                  validationTime,
                                  nullptr,
                                  nullptr,
                                  &returnedUsages)
            == SECSuccess)
        return CertificateStatus::Trusted;
    const PRErrorCode error = PR_GetError();
    if (error == SEC_ERROR_REVOKED_CERTIFICATE)
        return CertificateStatus::Revoked;
    if (error == SEC_ERROR_UNTRUSTED_ISSUER || error == SEC_ERROR_UNKNOWN_ISSUER || error == SEC_ERROR_UNTRUSTED_CERT
        || error == SEC_ERROR_CA_CERT_INVALID)
        return CertificateStatus::UntrustedIssuer;
    if (error == SEC_ERROR_EXPIRED_CERTIFICATE)
        return CertificateStatus::Expired;
    return CertificateStatus::UnknownIssuer;
}

// =============================================================================
// Signature State & Byte Range Validation
// =============================================================================

void resetValidationState(SignatureField& field)
{
    // Signature validation is repeatable; clear all derived state before
    // attempting to parse the new untrusted input.
    field.certificate = { };
    field.signerName.clear();
    field.signerSubjectDn.clear();
    field.signatureStatus = SignatureStatus::GenericError;
    field.certificateStatus = CertificateStatus::NotVerified;
    field.certificateStatusAtSigningTime = CertificateStatus::NotVerified;
    field.certificateStatusCurrent = CertificateStatus::NotVerified;
    field.signingTime = { };
    field.certificateValidationTime = { };
    field.hasTrustedTimestamp = false;
    field.hashAlgorithm = HashAlgorithm::Unknown;
    field.signsTotalDocument = false;
}

bool hashByteRange(int fd, PK11Context* hash, std::int64_t offset, std::int64_t length)
{
    if (!hash)
        return false;
    std::array<unsigned char, 64 * 1024> bytes;
    while (length > 0) {
        const auto count = ::pread(fd, bytes.data(), std::min<std::int64_t>(length, bytes.size()), offset);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0 || PK11_DigestOp(hash, bytes.data(), static_cast<unsigned int>(count)) != SECSuccess)
            return false;
        offset += count;
        length -= count;
    }
    return true;
}

bool parseAndValidateByteRange(const SignatureField& field,
                               std::int64_t sourceSize,
                               std::int64_t* firstLength,
                               std::int64_t* secondOffset,
                               std::int64_t* secondLength)
{
    // Validate ranges before seeking so malformed PDF data cannot cause an
    // out-of-bounds read or an integer calculation outside the source.
    if (field.byteRange.size() != 4)
        return false;
    *firstLength = field.byteRange[1];
    *secondOffset = field.byteRange[2];
    *secondLength = field.byteRange[3];
    if (field.byteRange[0] != 0 || *firstLength < 0 || *secondOffset < *firstLength || *secondLength < 0
        || *secondOffset > sourceSize || *secondLength > sourceSize - *secondOffset)
        return false;
    return true;
}

// =============================================================================
// Digest Algorithm Mapping & Signature Verification
// =============================================================================

HashAlgorithm hashAlgorithmForDigest(SECOidTag digestAlgorithm)
{
    switch (digestAlgorithm) {
    case SEC_OID_MD5:
        return HashAlgorithm::Md5;
    case SEC_OID_SHA1:
        return HashAlgorithm::Sha1;
    case SEC_OID_SHA224:
        return HashAlgorithm::Sha224;
    case SEC_OID_SHA256:
        return HashAlgorithm::Sha256;
    case SEC_OID_SHA384:
        return HashAlgorithm::Sha384;
    case SEC_OID_SHA512:
        return HashAlgorithm::Sha512;
    // SEC_OID_MD2 intentionally maps to Unknown – MD2 is deprecated and not used for PDF signatures.
    default:
        return HashAlgorithm::Unknown;
    }
}

struct DigestPrefix {
    SECOidTag algorithm = SEC_OID_UNKNOWN;
    std::int64_t length = 0;
    NssHashContext state;
};

NssHashContext hashSignaturePrefix(int fd, SECOidTag algorithm, std::int64_t length, DigestPrefix* prefix)
{
    if (prefix) {
        // Each PDF revision starts at offset zero. Clone the digest at the
        // signature gap so the shared state never includes a skipped range.
        if (prefix->algorithm != algorithm || prefix->length > length)
            *prefix = { algorithm, 0, { } };
        if (!prefix->state) {
            prefix->state.reset(PK11_CreateDigestContext(algorithm));
            if (prefix->state && PK11_DigestBegin(prefix->state.get()) != SECSuccess)
                prefix->state.reset();
        }
        if (prefix->state && hashByteRange(fd, prefix->state.get(), prefix->length, length - prefix->length)) {
            prefix->length = length;
            if (NssHashContext hash { PK11_CloneContext(prefix->state.get()) })
                return hash;
        } else {
            *prefix = { };
        }
    }

    NssHashContext hash(PK11_CreateDigestContext(algorithm));
    if (!hash || PK11_DigestBegin(hash.get()) != SECSuccess || !hashByteRange(fd, hash.get(), 0, length))
        return { };
    return hash;
}

void validateSignature(SignatureField& field, int fd, std::int64_t size, bool checkOcsp, DigestPrefix* prefix)
{
    // Validation proceeds in phases: validate the signed range, parse CMS,
    // hash the covered bytes, verify the signature, then classify the signer.
    const auto fallbackSigningTime = field.signingTime;
    resetValidationState(field);
    if (!field.signedField)
        return;
    if (field.byteRange.size() != 4) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    if (size < 0) {
        field.signatureStatus = SignatureStatus::GenericError;
        return;
    }
    if (field.cmsSignature.empty()) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    std::int64_t firstLength = 0, secondOffset = 0, secondLength = 0;
    if (!parseAndValidateByteRange(field, size, &firstLength, &secondOffset, &secondLength)) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    field.signsTotalDocument = secondOffset + secondLength == size;
    auto cms = ParsedCmsContext::parse(field.cmsSignature.data(), field.cmsSignature.size());
    if (!cms) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    CERTCertDBHandle* certdb = CERT_GetDefaultCertDB();
    const NssCertificate certificate = loadCmsSignerCertificate(cms.signedData, cms.signerInfo, certdb);
    if (!certificate) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    field.certificate = describeCertificate(certificate.get());
    field.signerName = field.certificate.subjectCommonName;
    field.signerSubjectDn = field.certificate.subjectDistinguishedName;
    const auto algorithm = NSS_CMSSignerInfo_GetDigestAlgTag(cms.signerInfo);
    field.hashAlgorithm = hashAlgorithmForDigest(algorithm);
    if (field.hashAlgorithm == HashAlgorithm::Unknown) {
        field.signatureStatus = SignatureStatus::DecodingError;
        return;
    }
    auto hash = hashSignaturePrefix(fd, algorithm, firstLength, prefix);
    if (!hash || !hashByteRange(fd, hash.get(), secondOffset, secondLength)) {
        field.signatureStatus = SignatureStatus::GenericError;
        return;
    }
    unsigned char digest[64];
    unsigned int digestLength = 0;
    if (PK11_DigestFinal(hash.get(), digest, &digestLength, sizeof(digest)) != SECSuccess) {
        field.signatureStatus = SignatureStatus::GenericError;
        return;
    }
    SECItem digestItem = { siBuffer, digest, digestLength };
    // CMS verifies the digest against the signed attributes; certificate trust
    // is evaluated separately below using the current validation time.
    const SECStatus verification = NSS_CMSSignerInfo_Verify(cms.signerInfo, &digestItem, nullptr);
    if (verification == SECSuccess) {
        field.signatureStatus = SignatureStatus::Valid;
    } else {
        switch (NSS_CMSSignerInfo_GetVerificationStatus(cms.signerInfo)) {
        case NSSCMSVS_BadSignature:
            field.signatureStatus = SignatureStatus::Invalid;
            break;
        case NSSCMSVS_DigestMismatch:
            field.signatureStatus = SignatureStatus::DigestMismatch;
            break;
        case NSSCMSVS_MalformedSignature:
            field.signatureStatus = SignatureStatus::DecodingError;
            break;
        default:
            field.signatureStatus = SignatureStatus::GenericError;
            break;
        }
    }
    PRTime signingTime = 0;
    const bool hasSignedTime = NSS_CMSSignerInfo_GetSigningTime(cms.signerInfo, &signingTime) == SECSuccess;
    const PRTime currentTime = PR_Now();
    field.certificateValidationTime = { true, currentTime / 1000 };
    if (hasSignedTime)
        field.signingTime = { true, signingTime / 1000 };
    else if (fallbackSigningTime.valid)
        field.signingTime = fallbackSigningTime;
    // CMS signingTime is signed by the signer but is not an RFC 3161 trusted
    // timestamp. Without an independently authenticated timestamp token, historical
    // trust cannot be verified; validate at the current evaluation time.
    field.hasTrustedTimestamp = false;
    field.certificateStatusCurrent = certificateStatusAt(certdb, certificate.get(), currentTime, checkOcsp);
    field.certificateStatusAtSigningTime = field.certificateStatusCurrent;
    field.certificateStatus = field.certificateStatusCurrent;
}

} // namespace

void detail::validateDetachedPdfSignatures(std::vector<SignatureField*> fields, int fd, bool checkOcsp)
{
    struct stat before { }, after { };
    const auto size = ::fstat(fd, &before) == 0 && S_ISREG(before.st_mode) ? before.st_size : -1;
    if (fields.size() > 1 && size >= 0) {
        std::ranges::stable_sort(fields, { }, [](const SignatureField* field) {
            return field->byteRange.size() == 4 ? field->byteRange[1] : 0;
        });
    }
    DigestPrefix prefix;
    for (auto* field : fields)
        validateSignature(*field, fd, size, checkOcsp, fields.size() > 1 ? &prefix : nullptr);

    if (size >= 0
        && (::fstat(fd, &after) != 0 || before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec
            || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec || before.st_ctim.tv_sec != after.st_ctim.tv_sec
            || before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)) {
        for (auto* field : fields)
            resetValidationState(*field);
    }
}

class SourceAccess {
public:
    static FileDescriptor open(const WorkerClient& client) { return client.openSourceInput(); }
};

void validateDocumentSignatures(const WorkerClient& client, std::span<model::PageInfo> pages, bool checkOcsp)
{
    std::vector<SignatureField*> fields;
    for (auto& page : pages)
        for (auto& field : page.signatureFields)
            if (field.signedField)
                fields.push_back(&field);
    if (fields.empty())
        return;
    if (const auto source = SourceAccess::open(client))
        detail::validateDetachedPdfSignatures(std::move(fields), source.get(), checkOcsp);
}

} // namespace paperbox::nss
