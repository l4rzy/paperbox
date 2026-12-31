// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal.hpp"
#include <algorithm>
#include <array>
#include <cryptohi.h>
#include <cstdio>
#include <fcntl.h>
#include <nss.h>
#include <paperbox/client.hpp>
#include <paperbox/nss/database.hpp>
#include <paperbox/nss/handles.hpp>
#include <secasn1.h>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(                                                                                              \
                stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #condition, nssErrorMessage(PR_GetError()).c_str());   \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

using namespace paperbox;
using namespace paperbox::model;
using namespace paperbox::nss;
namespace detail = paperbox::nss::detail;

struct Directory {
    std::filesystem::path path;

    Directory()
    {
        char pattern[] = "/tmp/paperbox-nss-XXXXXX";
        if (auto* dir = ::mkdtemp(pattern))
            path = dir;
    }

    ~Directory()
    {
        if (NSS_IsInitialized())
            NSS_Shutdown();
        std::error_code error;
        if (!path.empty())
            std::filesystem::remove_all(path, error);
    }
};

bool addIdentity(const char* nickname, bool ec)
{
    const std::lock_guard lock(nssMutex());
    const NssSlot slot(PK11_GetInternalKeySlot());
    CHECK(slot);
    CHECK(PK11_Authenticate(slot.get(), PR_TRUE, nullptr) == SECSuccess);
    PK11RSAGenParams rsa { 2048, 65537 };
    unsigned char p256[] { 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07 };
    SECItem curve { siBuffer, p256, sizeof(p256) };
    SECKEYPublicKey* publicKey = nullptr;
    NssPrivateKey key(PK11_GenerateKeyPair(slot.get(),
                                           ec ? CKM_EC_KEY_PAIR_GEN : CKM_RSA_PKCS_KEY_PAIR_GEN,
                                           ec ? static_cast<void*>(&curve) : static_cast<void*>(&rsa),
                                           &publicKey,
                                           PR_TRUE,
                                           PR_TRUE,
                                           nullptr));
    const NssPublicKey pub(publicKey);
    CHECK(key && pub);
    CERTName* name = CERT_AsciiToName("CN=Paperbox Test");
    CHECK(name);
    const NssArena nameArena(name->arena);
    const NssSubjectPublicKeyInfo info(SECKEY_CreateSubjectPublicKeyInfo(pub.get()));
    CHECK(info);
    const NssCertificateRequest request(CERT_CreateCertificateRequest(name, info.get(), nullptr));
    const auto time = PR_Now();
    const auto hour = PRTime { 3600 } * PR_USEC_PER_SEC;
    const NssValidity validity(CERT_CreateValidity(time - hour, time + hour));
    CHECK(request && validity);
    NssCertificate cert(CERT_CreateCertificate(ec ? 2 : 1, name, validity.get(), request.get()));
    const NssArena arena(PORT_NewArena(2048));
    CHECK(cert && arena);
    SECAlgorithmID algorithm { };
    CHECK(SECOID_SetAlgorithmID(arena.get(),
                                &algorithm,
                                ec ? SEC_OID_ANSIX962_ECDSA_SHA256_SIGNATURE : SEC_OID_PKCS1_SHA256_WITH_RSA_ENCRYPTION,
                                nullptr)
          == SECSuccess);
    cert->signature = algorithm;
    SECItem encoded { }, signedCert { };
    CHECK(SEC_ASN1EncodeItem(arena.get(), &encoded, cert.get(), CERT_CertificateTemplate));
    CHECK(SEC_DerSignDataWithAlgorithmID(
              arena.get(), &signedCert, encoded.data, static_cast<int>(encoded.len), key.get(), &algorithm)
          == SECSuccess);
    cert->signature = { };
    CHECK(PK11_ImportDERCert(slot.get(), &signedCert, key->pkcs11ID, const_cast<char*>(nickname), PR_FALSE)
          == SECSuccess);
    const NssCertificate imported(CERT_FindCertByNickname(CERT_GetDefaultCertDB(), nickname));
    CHECK(imported);
    CHECK(describeCertificate(imported.get()).subjectCommonName == "Paperbox Test");
    return true;
}

bool testCms(const std::filesystem::path& root)
{
    constexpr unsigned char signedBytes[] { 'a', 'c' };
    SigningInput input;
    CHECK(PK11_HashBuf(SEC_OID_SHA256, input.digest.data(), signedBytes, sizeof(signedBytes)) == SECSuccess);
    const FileDescriptor source(::open((root / "source").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600));
    CHECK(source && ::write(source.get(), "abc", 3) == 3);
    const auto provider = makeSigningProvider({ });
    input.certificateNickname = "unknown";
    CHECK(provider(input).result == SigningResult::KeyMissing);

    const std::pair<const char*, SignatureStatus> algorithms[] {
        { "rsa", SignatureStatus::Invalid },
        { "ec", SignatureStatus::DigestMismatch },
    };
    for (const auto& [nickname, badDigest] : algorithms) {
        input.certificateNickname = nickname;
        CHECK(checkSigningCertificatePassword(nickname, { }));
        CHECK(signingCertificateCommonName(nickname) == "Paperbox Test");
        CHECK(makeSigningProvider(std::string_view("bad\0password", 12))(input).result == SigningResult::BadPassphrase);
        const auto cms = provider(input);
        CHECK(cms.result == SigningResult::Success && !cms.cms.empty());

        struct Case {
            std::vector<std::int64_t> ranges;
            SignatureStatus status;
        };

        const Case cases[] {
            { { 0, 1, 2, 1 }, SignatureStatus::Valid },
            { { 0, 1, 1, 1 }, badDigest },
            { { 0, 2, 1, 1 }, SignatureStatus::DecodingError },
            { { 0, 1, 2, 2 }, SignatureStatus::DecodingError },
        };
        for (const auto& row : cases) {
            SignatureField field;
            field.signedField = true;
            field.byteRange = row.ranges;
            field.cmsSignature = cms.cms;
            detail::validateDetachedPdfSignatures({ &field }, source.get(), false);
            CHECK(field.signatureStatus == row.status);
            CHECK(::lseek(source.get(), 0, SEEK_CUR) == 3);
            if (row.status == SignatureStatus::Valid) {
                CHECK(field.hashAlgorithm == HashAlgorithm::Sha256 && field.signsTotalDocument);
                CHECK(field.certificateStatus == CertificateStatus::UntrustedIssuer);
            }
        }

        const auto validField = [&] {
            SignatureField field;
            field.signedField = true;
            field.byteRange = { 0, 1, 2, 1 };
            field.cmsSignature = cms.cms;
            return field;
        };

        SignatureField unsignedField = validField();
        unsignedField.signedField = false;
        detail::validateDetachedPdfSignatures({ &unsignedField }, source.get(), false);
        CHECK(unsignedField.signatureStatus == SignatureStatus::GenericError);

        SignatureField badRangeCount = validField();
        badRangeCount.byteRange = { 0, 1, 2 };
        detail::validateDetachedPdfSignatures({ &badRangeCount }, source.get(), false);
        CHECK(badRangeCount.signatureStatus == SignatureStatus::DecodingError);

        const std::array<std::vector<std::int64_t>, 4> invalidRanges {
            std::vector<std::int64_t> { 0, -1, 0, 0 },
            std::vector<std::int64_t> { 0, 2, 1, 1 },
            std::vector<std::int64_t> { 0, 1, 4, 0 },
            std::vector<std::int64_t> { 0, 1, 2, -1 },
        };
        for (const auto& ranges : invalidRanges) {
            SignatureField field = validField();
            field.byteRange = ranges;
            detail::validateDetachedPdfSignatures({ &field }, source.get(), false);
            CHECK(field.signatureStatus == SignatureStatus::DecodingError);
        }

        SignatureField emptyCms = validField();
        emptyCms.cmsSignature.clear();
        detail::validateDetachedPdfSignatures({ &emptyCms }, source.get(), false);
        CHECK(emptyCms.signatureStatus == SignatureStatus::DecodingError);

        SignatureField malformedCms = validField();
        malformedCms.cmsSignature = { 1, 2, 3 };
        detail::validateDetachedPdfSignatures({ &malformedCms }, source.get(), false);
        CHECK(malformedCms.signatureStatus == SignatureStatus::DecodingError);

        const FileDescriptor nullDevice(::open("/dev/null", O_RDONLY | O_CLOEXEC));
        CHECK(nullDevice);
        SignatureField nonRegular = validField();
        detail::validateDetachedPdfSignatures({ &nonRegular }, nullDevice.get(), false);
        CHECK(nonRegular.signatureStatus == SignatureStatus::GenericError);

        const FileDescriptor writeOnly(::open((root / "source").c_str(), O_WRONLY | O_CLOEXEC));
        CHECK(writeOnly);
        SignatureField unreadableFirst = validField();
        SignatureField unreadableSecond = validField();
        detail::validateDetachedPdfSignatures({ &unreadableFirst, &unreadableSecond }, writeOnly.get(), false);
        CHECK(unreadableFirst.signatureStatus == SignatureStatus::GenericError);
        CHECK(unreadableSecond.signatureStatus == SignatureStatus::GenericError);

        SignatureField fallbackTime = validField();
        fallbackTime.signingTime = { true, 123456 };
        detail::validateDetachedPdfSignatures({ &fallbackTime }, source.get(), false);
        if (std::string_view(nickname) == "rsa") {
            CHECK(fallbackTime.signingTime.valid && fallbackTime.signingTime.unixMilliseconds == 123456);
        } else {
            CHECK(fallbackTime.signingTime.unixMilliseconds != 123456);
        }

        SignatureField repeated = validField();
        detail::validateDetachedPdfSignatures({ &repeated }, source.get(), false);
        CHECK(repeated.signatureStatus == SignatureStatus::Valid && !repeated.certificate.null);
        repeated.cmsSignature.clear();
        detail::validateDetachedPdfSignatures({ &repeated }, source.get(), false);
        CHECK(repeated.signatureStatus == SignatureStatus::DecodingError && repeated.certificate.null);
        CHECK(repeated.signerName.empty() && repeated.signerSubjectDn.empty());
        CHECK(repeated.hashAlgorithm == HashAlgorithm::Unknown && !repeated.signsTotalDocument);

        SignatureField malformedFirst;
        malformedFirst.signedField = true;
        SignatureField validSecond = validField();
        SignatureField validThird = validField();
        detail::validateDetachedPdfSignatures({ &validThird, &malformedFirst, &validSecond }, source.get(), false);
        CHECK(malformedFirst.signatureStatus == SignatureStatus::DecodingError);
        CHECK(validSecond.signatureStatus == SignatureStatus::Valid);
        CHECK(validThird.signatureStatus == SignatureStatus::Valid);

        if (std::string_view(nickname) == "rsa") {
            constexpr std::array<unsigned char, 9> sha256Oid { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01 };
            const std::pair<unsigned char, HashAlgorithm> digestVariants[] {
                { 0x02, HashAlgorithm::Sha384 },
                { 0x03, HashAlgorithm::Sha512 },
                { 0x04, HashAlgorithm::Sha224 },
                { 0x7f, HashAlgorithm::Unknown },
            };
            for (const auto& [lastByte, expected] : digestVariants) {
                auto altered = cms.cms;
                std::size_t replacements = 0;
                for (std::size_t i = 0; i + sha256Oid.size() <= altered.size(); ++i) {
                    if (std::equal(sha256Oid.begin(), sha256Oid.end(), altered.begin() + i)) {
                        altered[i + sha256Oid.size() - 1] = lastByte;
                        ++replacements;
                    }
                }
                CHECK(replacements > 0);
                SignatureField field = validField();
                field.cmsSignature = std::move(altered);
                detail::validateDetachedPdfSignatures({ &field }, source.get(), false);
                CHECK(field.hashAlgorithm == expected);
                if (expected == HashAlgorithm::Unknown)
                    CHECK(field.signatureStatus == SignatureStatus::DecodingError);
            }
        }
    }
    CHECK(signingCertificates().size() == 2);
    return true;
}

bool testDocuments(const std::filesystem::path& root, const char* worker, const std::filesystem::path& fixtures)
{
    WorkerClient client;
    CHECK(client.startSession({ worker, { }, { }, { } }));
    auto unsignedDocument = client.open(fixtures / "forms/application.pdf");
    CHECK(unsignedDocument);
    validateDocumentSignatures(client, unsignedDocument->pages, false);
    CHECK(client.close());
    // Sign with the certificate created for this run so expiry cannot change the fixture.
    CHECK(client.open(fixtures / "forms/application.pdf"));
    SignOptions request;
    request.page = 0;
    request.rectangle = { .1, .1, .5, .2 };
    request.certificateNickname = "ec";
    request.certificateSubjectCommonName = "Paperbox Test";
    request.appearance.elements = SignatureElementSimple;
    const auto output = root / "signed.pdf";
    const auto response = client.signToFile(request, makeSigningProvider({ }), output);
    CHECK(response.result == SigningResult::Success);
    CHECK(client.close());

    const auto tampered = root / "tampered.pdf";
    std::error_code copyError;
    CHECK(std::filesystem::copy_file(output, tampered, copyError));
    {
        const FileDescriptor file(::open(tampered.c_str(), O_RDWR | O_CLOEXEC));
        CHECK(file);
        // Change the signed PDF version digit without shifting the byte range.
        char header[8] { };
        CHECK(::pread(file.get(), header, sizeof(header), 0) == sizeof(header));
        CHECK(std::string_view(header, sizeof(header)).starts_with("%PDF-1."));
        const char minor = header[7] == '7' ? '6' : '7';
        CHECK(::pwrite(file.get(), &minor, 1, 7) == 1);
        CHECK(::lseek(file.get(), 0, SEEK_END) >= 0 && ::write(file.get(), "\n", 1) == 1);
    }

    struct Case {
        std::filesystem::path path;
        SignatureStatus status;
        bool total;
    };

    const Case cases[] {
        { output, SignatureStatus::Valid, true },
        { tampered, SignatureStatus::DigestMismatch, false },
    };
    for (const auto& row : cases) {
        auto opened = client.open(row.path);
        CHECK(opened);
        auto& pages = opened->pages;
        validateDocumentSignatures(client, pages, false);
        CHECK(!pages.empty() && pages.front().signatureFields.size() == 1);
        const auto& field = pages.front().signatureFields.front();
        CHECK(field.signatureStatus == row.status && field.signsTotalDocument == row.total);
        CHECK(field.signerName == "Paperbox Test" && field.hashAlgorithm == HashAlgorithm::Sha256);
        CHECK(client.close());
    }
    return true;
}

bool run(int argc, char** argv)
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto database = "sql:" + directory.path.string();
    CHECK(initializeNss(database) == RuntimeMode::ReadWrite);
    CHECK(initializeNss() == RuntimeMode::ReadWrite && activeRuntime().database == database);
    CHECK(initializeNss(database + "-other") == RuntimeMode::Unavailable);
    CHECK(addIdentity("ec", true));
    if (argc == 3)
        return testDocuments(directory.path, argv[1], argv[2]);
    return addIdentity("rsa", false) && testCms(directory.path);
}

} // namespace

int main(int argc, char** argv)
{
    return run(argc, argv) ? 0 : 1;
}
