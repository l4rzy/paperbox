#include "engine/mupdf_helpers.hpp"
#include "engine/pdf/document.hpp"
#include "genpdf.hpp"
#include "internal/protocol/types.hpp"

#include "support/export_document.hpp"
#include <QBuffer>
#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QList>
#include <QScopeGuard>
#include <QTemporaryFile>
#include <QTest>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <unistd.h>

#ifndef TEST_SIGNATURE_PDF_DIR
#define TEST_SIGNATURE_PDF_DIR "."
#endif

namespace {

bool openDocument(paperbox::worker::engine::PdfDocument& document,
                  QFile& source,
                  const QString& path,
                  std::string& error)
{
    if (!source.open(QIODevice::ReadOnly)) {
        error = source.errorString().toStdString();
        return false;
    }
    return document.openFd(::dup(source.handle()), path.toStdString(), &error);
}

QByteArray rawSignatureGap(QFile& source, const ::paperbox::model::SignatureField& field)
{
    if (field.byteRange.size() != 4)
        return { };
    const qint64 gapOffset = field.byteRange[0] + field.byteRange[1];
    const qint64 gapEnd = field.byteRange[2];
    if (gapOffset < 0 || gapEnd < gapOffset || !source.seek(gapOffset))
        return { };
    return source.read(gapEnd - gapOffset);
}

QByteArray cmsFromSignatureGap(const QByteArray& gap)
{
    if (gap.size() < 2 || gap.front() != '<' || gap.back() != '>')
        return { };
    return QByteArray::fromHex(gap.mid(1, gap.size() - 2));
}

std::vector<std::uint8_t> signatureTestPng()
{
    QImage image(3, 2, QImage::Format_ARGB32);
    image.fill(Qt::blue);
    QByteArray encoded;
    QBuffer buffer(&encoded);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
        return { };
    return { encoded.begin(), encoded.end() };
}

bool createReadOnlySignaturePDF(fz_context* context, const QString& path)
{
    bool saved = false;
    fz_try(context)
    {
        pdf_document* document = pdf_create_document(context);
        const char* emptyContent = "q Q\n";
        fz_buffer* contents = fz_new_buffer_from_copied_data(
            context, reinterpret_cast<const unsigned char*>(emptyContent), std::strlen(emptyContent));
        pdf_obj* pageObject = pdf_add_page(context, document, { 0, 0, 612, 792 }, 0, nullptr, contents);
        pdf_insert_page(context, document, -1, pageObject);
        pdf_page* page = pdf_load_page(context, document, 0);
        pdf_annot* widget = pdf_create_signature_widget(context, page, const_cast<char*>("ReadOnlySignature"));
        pdf_set_annot_rect(context, widget, { 72, 650, 240, 700 });
        pdf_obj* field = pdf_annot_obj(context, widget);
        const int flags = pdf_dict_get_int(context, field, PDF_NAME(Ff)) | PDF_FIELD_IS_READ_ONLY;
        pdf_dict_put_int(context, field, PDF_NAME(Ff), flags);
        pdf_update_page(context, page);
        pdf_drop_annot(context, widget);
        pdf_drop_page(context, page);
        pdf_drop_obj(context, pageObject);
        fz_drop_buffer(context, contents);
        pdf_save_document(context, document, QFile::encodeName(path).constData(), &pdf_default_write_options);
        pdf_drop_document(context, document);
        saved = true;
    }
    fz_catch(context)
    {
    }
    return saved;
}

bool writePdfObjects(const QString& path, const QList<QByteArray>& objects)
{
    QByteArray data("%PDF-1.7\n");
    QList<qsizetype> offsets;
    for (qsizetype index = 0; index < objects.size(); ++index) {
        offsets.push_back(data.size());
        data += QByteArray::number(index + 1) + " 0 obj\n" + objects[index] + "\nendobj\n";
    }
    const qsizetype xref = data.size();
    data += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const auto offset : offsets)
        data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    data += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
        + QByteArray::number(xref) + "\n%%EOF\n";
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

bool writeSignedSignaturePdf(const QString& path, const QByteArray& subFilter)
{
    return writePdfObjects(path,
                           { "<< /Type /Catalog /Pages 2 0 R /AcroForm 4 0 R >>",
                             "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                             "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots [5 0 R] >>",
                             "<< /Fields [5 0 R] >>",
                             "<< /Type /Annot /Subtype /Widget /FT /Sig /T (RawSignature) /P 3 0 R "
                             "/Rect [50 50 150 90] /V 6 0 R >>",
                             "<< /Type /Sig /SubFilter /" + subFilter
                                 + " /ByteRange [0 0 0 0] /Contents <00> /Name (Test Signer) >>" });
}

} // namespace

class TestWorkerSignature : public QObject {
    Q_OBJECT

private slots:

    void extractsSignatureData()
    {
        const QString path = QStringLiteral(TEST_SIGNATURE_PDF_DIR) + QStringLiteral("/digital_signature.pdf");
        QFile source(path);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, path, error), error.c_str());

        bool foundSignedField = false;
        for (int pageNumber = 0; pageNumber < document.pageCount(); ++pageNumber) {
            error.clear();
            const auto details = document.pageDetails(pageNumber, &error);
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(details.signatures.size(), size_t(1));
            for (const auto& field : details.signatures) {
                if (!field.signedField)
                    continue;
                foundSignedField = true;
                QCOMPARE(field.partialName, std::string("Signature2"));
                QCOMPARE(field.signerName, std::string("John B Harris"));
                QCOMPARE(field.reason, std::string("I am the author of this document"));
                QCOMPARE(field.subFilter, std::string("adbe.pkcs7.detached"));
                QCOMPARE(field.signingTime.unixMilliseconds, std::int64_t(1'247'755'667'000));
                QCOMPARE(field.byteRange.size(), size_t(4));
                QCOMPARE(field.byteRange[0], std::int64_t(0));
                QCOMPARE(field.byteRange[1], std::int64_t(227'012));
                QCOMPARE(field.byteRange[2], std::int64_t(248'956));
                QCOMPARE(field.byteRange[3], std::int64_t(23'362));
                QVERIFY(field.signsTotalDocument);

                const QByteArray rawGap = rawSignatureGap(source, field);
                const QByteArray expectedCms = cmsFromSignatureGap(rawGap);
                const QByteArray actualCms(reinterpret_cast<const char*>(field.cmsSignature.data()),
                                           static_cast<qsizetype>(field.cmsSignature.size()));
                QCOMPARE(rawGap.size(), 21'944);
                QCOMPARE(expectedCms.size(), 10'971);
                QCOMPARE(actualCms, expectedCms);
                QCOMPARE(QCryptographicHash::hash(actualCms, QCryptographicHash::Sha256),
                         QByteArray::fromHex("d9333a3b75edff14e4a1e9f1ca1c0ef78c603a957b495fbac787c07b3f807ae0"));
            }
        }
        QVERIFY2(foundSignedField, "worker found no signed signature field");
    }

    void formatsSignatureDate()
    {
        // Pin the timezone so expectations are deterministic.
        const QByteArray previousTimeZone = qgetenv("TZ");
        ::setenv("TZ", "America/Chicago", 1);
        ::tzset();
        const auto restoreTimeZone = qScopeGuard([&] {
            if (previousTimeZone.isEmpty())
                ::unsetenv("TZ");
            else
                ::setenv("TZ", previousTimeZone.constData(), 1);
            ::tzset();
        });

        using paperbox::worker::engine::formatSignatureDate;
        // TZ=America/Chicago: 2026-09-07 13:14 CDT.
        QCOMPARE(QString::fromStdString(formatSignatureDate(1'788'804'840)), QStringLiteral("Sep 7, 2026 13:14 CDT"));
        // Epoch 0: two-digit day must not be stripped.
        QCOMPARE(QString::fromStdString(formatSignatureDate(0)), QStringLiteral("Dec 31, 1969 18:00 CST"));
    }

    void failingCmsCleansUpAppearanceState_data()
    {
        QTest::addColumn<bool>("customDisplayDate");
        QTest::newRow("generated-date") << false;
        QTest::newRow("supplied-date") << true;
    }

    void failingCmsCleansUpAppearanceState()
    {
        QFETCH(bool, customDisplayDate);
        // A CMS callback failure throws after the worker has built the
        // signature appearance text; the owning strings must be destroyed on
        // that longjmp path (LeakSanitizer catches a regression here).
        QTemporaryFile sourceFile;
        QVERIFY(sourceFile.open());
        const QString sourcePath = sourceFile.fileName();
        sourceFile.close();
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);

        QFile source(sourcePath);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, sourcePath, error), error.c_str());

        const auto details = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(details.signatures.size(), size_t(1));
        QVERIFY(!details.signatures.front().signedField);

        const auto failingCms = [](const std::array<std::uint8_t, 32>&, const std::string&) {
            return ::paperbox::CmsResult { ::paperbox::model::SigningResult::GenericError, "rejected by test", { } };
        };

        QTemporaryFile output;
        QVERIFY(output.open());
        const int outputFd = ::dup(output.handle());
        QVERIFY(outputFd >= 0);
        ::paperbox::model::SigningResult signingResult;
        const bool signedPdf = document.signFd(
            ::paperbox::model::SignOptions {
                .page = 0,
                .rectangle = { .1, .1, .5, .2 },
                .certificateNickname = "paperbox-test",
                .certificateSubjectCommonName = "Paperbox Test Signer",
                .existingFieldObjectNumber = details.signatures.front().objectNumber,
                .appearance = { .elements = ::paperbox::model::SignatureElementSimple,
                                .reason = "Rejected approval",
                                .location = "Winnipeg",
                                .signingDisplayDate = customDisplayDate ? std::string(128, 'x') : std::string(),
                                .backgroundImage = { } },
            },
            failingCms,
            outputFd,
            &signingResult,
            &error);
        QVERIFY2(!signedPdf, "signing must fail when the CMS callback is rejected");
        errno = 0;
        QCOMPARE(::fcntl(outputFd, F_GETFD), -1);
        QCOMPARE(errno, EBADF);
        QCOMPARE(signingResult, ::paperbox::model::SigningResult::GenericError);
        QVERIFY(!error.empty());
        error.clear();
        const auto restored = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(restored.signatures.size(), size_t(1));
        QVERIFY(!restored.signatures.front().signedField);
        QVERIFY(restored.signatures.front().reason.empty());
        QVERIFY(restored.signatures.front().location.empty());
    }

    void successfulSigningCoversAppearancePaths_data()
    {
        QTest::addColumn<bool>("existingField");
        QTest::addColumn<int>("elements");
        QTest::addColumn<bool>("background");
        QTest::addColumn<bool>("emblem");
        QTest::addColumn<bool>("border");
        QTest::addColumn<bool>("customDisplayDate");
        QTest::addColumn<bool>("metadata");

        QTest::newRow("new-rich")
            << false << int(::paperbox::model::SignatureElementDefault) << false << false << false << false << true;
        QTest::newRow("new-empty") << false << 0 << false << false << false << false << false;
        QTest::newRow("existing-date")
            << true << int(::paperbox::model::SignatureElementSimple) << false << false << false << true << false;
        const int labelsWithBackground = int(::paperbox::model::SignatureElement::Labels)
            | int(::paperbox::model::SignatureElement::DistinguishedName)
            | int(::paperbox::model::SignatureElement::Location);
        QTest::newRow("existing-background-border")
            << true << labelsWithBackground << true << false << true << true << true;
        const int emblemElements = int(::paperbox::model::SignatureElement::TextName)
            | int(::paperbox::model::SignatureElement::Date);
        QTest::newRow("existing-emblem") << true << emblemElements << false << true << true << false << false;
    }

    void successfulSigningCoversAppearancePaths()
    {
        QFETCH(bool, existingField);
        QFETCH(int, elements);
        QFETCH(bool, background);
        QFETCH(bool, emblem);
        QFETCH(bool, border);
        QFETCH(bool, customDisplayDate);
        QFETCH(bool, metadata);

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString sourcePath = directory.filePath(QStringLiteral("source.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);

        QFile source(sourcePath);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, sourcePath, error), error.c_str());
        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));

        const QString outputPath = directory.filePath(QStringLiteral("signed.pdf"));
        const int outputFd = ::open(QFile::encodeName(outputPath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);

        const auto png = signatureTestPng();
        QVERIFY(!png.empty());
        constexpr std::int64_t signingEpoch = 1'788'804'840;
        const std::vector<std::uint8_t> cms { 0x30, 0x03, 0x02, 0x01, 0x01 };
        unsigned callbackCount = 0;
        std::string callbackNickname;
        bool digestWasPopulated = false;
        const ::paperbox::model::SignOptions options {
            .page = 0,
            .rectangle = { .left = .1, .top = .1, .right = .5, .bottom = .3 },
            .certificateNickname = "paperbox-test",
            .certificateSubjectCommonName = "Alice Test Signer",
            .existingFieldObjectNumber = existingField ? fields.front().objectNumber : -1,
            .appearance = { .elements = static_cast<std::uint8_t>(elements),
                            .reason = metadata ? std::string("Approved for release") : std::string(),
                            .location = metadata ? std::string("Winnipeg") : std::string(),
                            .signingEpochSeconds = signingEpoch,
                            .signingDisplayDate = customDisplayDate ? std::string("Sep 7, 2026 13:14 CDT")
                                                                    : std::string(),
                            .backgroundImage = background ? png : std::vector<std::uint8_t>(),
                            .drawBorder = border,
                            .emblemImage = emblem ? png : std::vector<std::uint8_t>() },
        };
        ::paperbox::model::SigningResult signingResult = ::paperbox::model::SigningResult::GenericError;
        const bool signedPdf = document.signFd(
            options,
            [&](const std::array<std::uint8_t, 32>& digest, const std::string& nickname) -> ::paperbox::CmsResult {
                ++callbackCount;
                callbackNickname = nickname;
                for (const auto byte : digest) {
                    if (byte != 0) {
                        digestWasPopulated = true;
                        break;
                    }
                }
                return { ::paperbox::model::SigningResult::Success, { }, cms };
            },
            outputFd,
            &signingResult,
            &error);
        QVERIFY2(signedPdf, error.c_str());
        QCOMPARE(signingResult, ::paperbox::model::SigningResult::Success);
        QCOMPARE(callbackCount, 1u);
        QCOMPARE(callbackNickname, std::string("paperbox-test"));
        QVERIFY(digestWasPopulated);
        errno = 0;
        QCOMPARE(::fcntl(outputFd, F_GETFD), -1);
        QCOMPARE(errno, EBADF);

        QFile signedFile(outputPath);
        paperbox::worker::engine::PdfDocument signedDocument;
        QVERIFY2(openDocument(signedDocument, signedFile, outputPath, error), error.c_str());
        const auto signedFields = signedDocument.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(signedFields.size(), existingField ? size_t(1) : size_t(2));
        const auto signedField = std::find_if(signedFields.begin(), signedFields.end(), [](const auto& field) {
            return field.signedField;
        });
        QVERIFY(signedField != signedFields.end());
        QVERIFY(!signedField->partialName.empty());
        QVERIFY(signedField->visible);
        QCOMPARE(signedField->reason, options.appearance.reason);
        QCOMPARE(signedField->location, options.appearance.location);
        QCOMPARE(signedField->signingTime.valid, true);
        QCOMPARE(signedField->signingTime.unixMilliseconds, signingEpoch * 1000);
        QVERIFY(signedField->signsTotalDocument);
        QCOMPARE(signedField->byteRange.size(), size_t(4));
        QVERIFY(signedField->cmsSignature.size() >= cms.size());
        QVERIFY(std::equal(cms.begin(), cms.end(), signedField->cmsSignature.begin()));

        const QString secondOutputPath = directory.filePath(QStringLiteral("signed-again.pdf"));
        const int secondOutputFd = ::open(
            QFile::encodeName(secondOutputPath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(secondOutputFd >= 0);
        error.clear();
        QVERIFY(!signedDocument.signFd(
            { .page = 0,
              .rectangle = { },
              .certificateNickname = "paperbox-test",
              .certificateSubjectCommonName = "Alice Test Signer",
              .existingFieldObjectNumber = signedField->objectNumber,
              .appearance = { } },
            [](const std::array<std::uint8_t, 32>&, const std::string&) -> ::paperbox::CmsResult {
                return { ::paperbox::model::SigningResult::Success, { }, { 0x01 } };
            },
            secondOutputFd,
            &signingResult,
            &error));
        QVERIFY(error.find("already signed") != std::string::npos);
        QVERIFY(::fcntl(secondOutputFd, F_GETFD) < 0);
    }

    void rejectsUnavailableSignatureTargets()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const auto trySign = [&](paperbox::worker::engine::PdfDocument& document,
                                 std::int32_t objectNumber,
                                 const QString& fileName) {
            const int fd = ::open(
                QFile::encodeName(directory.filePath(fileName)).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
            if (fd < 0)
                return std::string("open failed");
            std::string error;
            ::paperbox::model::SigningResult result = ::paperbox::model::SigningResult::Success;
            const bool signedPdf = document.signFd(
                { .page = 0,
                  .rectangle = { },
                  .certificateNickname = "paperbox-test",
                  .certificateSubjectCommonName = "Alice Test Signer",
                  .existingFieldObjectNumber = objectNumber,
                  .appearance = { } },
                [](const std::array<std::uint8_t, 32>&, const std::string&) -> ::paperbox::CmsResult {
                    return { ::paperbox::model::SigningResult::Success, { }, { 0x01 } };
                },
                fd,
                &result,
                &error);
            if (signedPdf || result != ::paperbox::model::SigningResult::GenericError
                || ::fcntl(fd, F_GETFD) >= 0)
                return std::string("unexpected signing result");
            return error;
        };

        const QString sourcePath = directory.filePath(QStringLiteral("source.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);
        QFile source(sourcePath);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, sourcePath, error), error.c_str());
        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));
        QVERIFY(trySign(document, fields.front().objectNumber + 1000, QStringLiteral("missing.pdf"))
                    .find("no longer exists")
            != std::string::npos);

        const QString readOnlyPath = directory.filePath(QStringLiteral("readonly.pdf"));
        context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        QVERIFY(createReadOnlySignaturePDF(context, readOnlyPath));
        fz_drop_context(context);
        QFile readOnlyFile(readOnlyPath);
        paperbox::worker::engine::PdfDocument readOnlyDocument;
        error.clear();
        QVERIFY2(openDocument(readOnlyDocument, readOnlyFile, readOnlyPath, error), error.c_str());
        const auto readOnlyFields = readOnlyDocument.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(readOnlyFields.size(), size_t(1));
        QVERIFY(readOnlyFields.front().readOnly);
        QVERIFY(trySign(readOnlyDocument, readOnlyFields.front().objectNumber, QStringLiteral("readonly-out.pdf"))
                    .find("read-only")
            != std::string::npos);

        const QString textPath = directory.filePath(QStringLiteral("text-field.pdf"));
        context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createEditableTextFieldPDF(context, textPath);
        fz_drop_context(context);
        QFile textFile(textPath);
        paperbox::worker::engine::PdfDocument textDocument;
        error.clear();
        QVERIFY2(openDocument(textDocument, textFile, textPath, error), error.c_str());
        const auto formFields = textDocument.pageDetails(0, &error).formFields;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(formFields.size(), size_t(1));
        QVERIFY(trySign(textDocument, formFields.front().pdfObjectNumber, QStringLiteral("text-out.pdf"))
                    .find("not a signature field")
            != std::string::npos);
    }

    void extractsSignatureHashAlgorithms_data()
    {
        QTest::addColumn<QByteArray>("subFilter");
        QTest::addColumn<int>("algorithm");
        using Algorithm = ::paperbox::model::HashAlgorithm;
        QTest::newRow("sha256") << QByteArray("adbe.pkcs7.sha256") << int(Algorithm::Sha256);
        QTest::newRow("sha384") << QByteArray("adbe.pkcs7.sha384") << int(Algorithm::Sha384);
        QTest::newRow("sha512") << QByteArray("adbe.pkcs7.sha512") << int(Algorithm::Sha512);
        QTest::newRow("sha1") << QByteArray("adbe.pkcs7.sha1") << int(Algorithm::Sha1);
        QTest::newRow("md5") << QByteArray("adbe.pkcs7.md5") << int(Algorithm::Md5);
    }

    void extractsSignatureHashAlgorithms()
    {
        QFETCH(QByteArray, subFilter);
        QFETCH(int, algorithm);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("raw-signature.pdf"));
        QVERIFY(writeSignedSignaturePdf(path, subFilter));

        QFile source(path);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, path, error), error.c_str());
        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));
        QVERIFY(fields.front().signedField);
        QCOMPARE(fields.front().subFilter, subFilter.toStdString());
        QCOMPARE(fields.front().hashAlgorithm, static_cast<::paperbox::model::HashAlgorithm>(algorithm));
        QCOMPARE(fields.front().cmsSignature, std::vector<std::uint8_t> { 0 });
    }

    void invalidAppearanceImagesPreserveDocumentState()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString sourcePath = directory.filePath(QStringLiteral("source.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);

        QFile source(sourcePath);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, sourcePath, error), error.c_str());
        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));

        const auto successCms = [](const std::array<std::uint8_t, 32>&, const std::string&) {
            return ::paperbox::CmsResult { ::paperbox::model::SigningResult::Success, { }, { 0x30, 0x00 } };
        };

        const QString fallbackPath = directory.filePath(QStringLiteral("fallback.pdf"));
        const int fallbackFd = ::open(QFile::encodeName(fallbackPath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fallbackFd >= 0);
        ::paperbox::model::SigningResult result = ::paperbox::model::SigningResult::GenericError;
        QVERIFY2(document.signFd(
                     { .page = 0,
                       .rectangle = { .left = .1, .top = .1, .right = .5, .bottom = .3 },
                       .certificateNickname = "paperbox-test",
                       .certificateSubjectCommonName = "Alice Test Signer",
                       .existingFieldObjectNumber = fields.front().objectNumber,
                       .appearance = { .backgroundImage = { 1, 2, 3 } } },
                     successCms,
                     fallbackFd,
                     &result,
                     &error),
                 error.c_str());
        QCOMPARE(result, ::paperbox::model::SigningResult::Success);
        QVERIFY(::fcntl(fallbackFd, F_GETFD) < 0);

        const QString sourceAgainPath = directory.filePath(QStringLiteral("source-again.pdf"));
        context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourceAgainPath);
        fz_drop_context(context);
        QFile sourceAgain(sourceAgainPath);
        paperbox::worker::engine::PdfDocument emblemDocument;
        error.clear();
        QVERIFY2(openDocument(emblemDocument, sourceAgain, sourceAgainPath, error), error.c_str());
        const auto emblemFields = emblemDocument.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(emblemFields.size(), size_t(1));

        QTemporaryFile output;
        QVERIFY(output.open());
        const int outputFd = ::dup(output.handle());
        QVERIFY(outputFd >= 0);
        error.clear();
        result = ::paperbox::model::SigningResult::Success;
        QVERIFY(!emblemDocument.signFd(
            { .page = 0,
              .rectangle = { .left = .1, .top = .1, .right = .5, .bottom = .3 },
              .certificateNickname = "paperbox-test",
              .certificateSubjectCommonName = "Alice Test Signer",
              .existingFieldObjectNumber = emblemFields.front().objectNumber,
              .appearance = { .emblemImage = { 1, 2, 3 } } },
            successCms,
            outputFd,
            &result,
            &error));
        QVERIFY(!error.empty());
        QVERIFY(::fcntl(outputFd, F_GETFD) < 0);
        error.clear();
        const auto restored = emblemDocument.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(restored.signatures.size(), size_t(1));
        QVERIFY(!restored.signatures.front().signedField);
    }

    void signingRejectsInvalidRequestsAndOutputFds()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString sourcePath = directory.filePath(QStringLiteral("source.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);

        QFile source(sourcePath);
        paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(openDocument(document, source, sourcePath, error), error.c_str());
        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));

        const auto accept = [](const std::array<std::uint8_t, 32>&, const std::string&) {
            return ::paperbox::CmsResult { ::paperbox::model::SigningResult::Success, { }, { 0x30, 0x00 } };
        };
        const auto options = [&](int page, std::string nickname) {
            return ::paperbox::model::SignOptions {
                .page = page,
                .rectangle = { .left = .1, .top = .1, .right = .5, .bottom = .3 },
                .certificateNickname = std::move(nickname),
                .certificateSubjectCommonName = "Alice Test Signer",
                .existingFieldObjectNumber = fields.front().objectNumber,
                .appearance = { }
            };
        };
        const auto expectRejected = [&](int fd, const ::paperbox::model::SignOptions& request, const char* message) {
            error.clear();
            ::paperbox::model::SigningResult result = ::paperbox::model::SigningResult::Success;
            const bool signedPdf = document.signFd(request, accept, fd, &result, &error);
            return !signedPdf && result == ::paperbox::model::SigningResult::GenericError && error == message
                && (fd < 0 || ::fcntl(fd, F_GETFD) < 0);
        };

        QTemporaryFile output;
        QVERIFY(output.open());
        const int invalidPageFd = ::dup(output.handle());
        QVERIFY(invalidPageFd >= 0);
        QVERIFY(expectRejected(invalidPageFd, options(1, "paperbox-test"), "sign request is invalid"));
        const int emptyNicknameFd = ::dup(output.handle());
        QVERIFY(emptyNicknameFd >= 0);
        QVERIFY(expectRejected(emptyNicknameFd, options(0, ""), "sign request is invalid"));
        QVERIFY(expectRejected(-1, options(0, "paperbox-test"), "sign request is invalid"));

        const int closedFd = ::dup(output.handle());
        QVERIFY(closedFd >= 0);
        ::close(closedFd);
        QVERIFY(expectRejected(closedFd, options(0, "paperbox-test"), "could not adopt output FD"));
    }
};

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    TestWorkerSignature test;
    return QTest::qExec(&test, argc, argv);
}

#include "signature.moc"
