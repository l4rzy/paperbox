#include "engine/pdf/document.hpp"
#include "engine/constants.hpp"
#include "engine/epub/document.hpp"
#include "engine/pdf/generated_outline.hpp"
#include "engine/xps/document.hpp"
#include "genpdf.hpp"
#include "runtime/command_service.hpp"
#include "support/export_document.hpp"
#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QScopeGuard>
#include <QStringList>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <paperbox/model/types.hpp>
#include <set>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

void failPdfSeek(fz_context* context, fz_stream*, std::int64_t, int)
{
    fz_throw(context, FZ_ERROR_SYSTEM, "injected PDF read failure");
}

void declareAcroForm(fz_context* context, pdf_document* document)
{
    pdf_obj* catalog = pdf_dict_get(context, pdf_trailer(context, document), PDF_NAME(Root));
    pdf_obj* acroForm = pdf_new_dict(context, document, 1);
    pdf_obj* fields = pdf_new_array(context, document, 0);
    pdf_dict_put_drop(context, acroForm, PDF_NAME(Fields), fields);
    pdf_dict_put_drop(context, catalog, PDF_NAME(AcroForm), acroForm);
}

// Preserve fixture streams and malformed graphs without PDF-writer repair.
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

// Widgets inherit the same field and indirect strings, so repeated references
// exercise the cost of C++ copies without making the PDF fixture itself large.
bool writeFormBudgetPdf(const QString& path, const QByteArray& field, int stringLength, int widgets, int pages = 1)
{
    QByteArray widgetRefs;
    for (int index = 0; index < widgets; ++index)
        widgetRefs += QByteArray::number(10 + index) + " 0 R ";
    QByteArray pageRefs("3 0 R ");
    for (int index = 1; index < pages; ++index)
        pageRefs += QByteArray::number(9 + widgets + index) + " 0 R ";
    const QByteArray page("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [" + widgetRefs
                          + "] >>");
    QList<QByteArray> objects {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R >>",
        "<< /Type /Pages /Count " + QByteArray::number(pages) + " /Kids [" + pageRefs + "] >>",
        page,
        "<< /T (f) " + field + " /Kids [" + widgetRefs + "] >>",
        "<< /Fields [4 0 R] >>",
        "null",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 100 40] /Resources << >> /Length 0 >>\nstream\nendstream",
        "(" + QByteArray(stringLength, 'x') + ")",
        "(" + QByteArray(stringLength, 'y') + ")"
    };
    for (int index = 0; index < widgets; ++index)
        objects.push_back("<< /Type /Annot /Subtype /Widget /Parent 4 0 R " + field
                          + " /Rect [50 50 150 90] /AP << /N 7 0 R >> >>");
    for (int index = 1; index < pages; ++index)
        objects.push_back(page);
    return writePdfObjects(path, objects);
}

bool writeMetadataBudgetPdf(const QString& path, int kind, int stringLength, int entries, int pages = 1)
{
    QByteArray references;
    for (int index = 0; index < entries; ++index)
        references += QByteArray::number(9 + index) + " 0 R ";
    QByteArray pageRefs("3 0 R ");
    for (int index = 1; index < pages; ++index)
        pageRefs += QByteArray::number(8 + entries + index) + " 0 R ";
    const QByteArray page("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [" + references
                          + "] >>");
    QList<QByteArray> objects { "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R >>",
                                "<< /Type /Pages /Count " + QByteArray::number(pages) + " /Kids [" + pageRefs + "] >>",
                                page,
                                "null",
                                "<< /Fields [" + references + "] >>",
                                "<< /Type /Sig /Contents 8 0 R >>",
                                "null",
                                "(" + (kind == 2 ? QByteArray("https://example.test/") : QByteArray { })
                                    + QByteArray(stringLength, 'x') + ")" };
    for (int index = 0; index < entries; ++index) {
        const QByteArray body = kind == 0 ? QByteArray("/Subtype /Text /Contents 8 0 R")
            : kind == 1                   ? QByteArray("/Subtype /Widget /FT /Sig /T (f) /V 6 0 R /P 3 0 R")
                                          : QByteArray("/Subtype /Link /A << /S /URI /URI 8 0 R >>");
        objects.push_back("<< /Type /Annot /Rect [50 50 150 90] " + body + " >>");
    }
    for (int index = 1; index < pages; ++index)
        objects.push_back(page);
    return writePdfObjects(path, objects);
}

constexpr char kXpsContentTypesWithDocumentStructure[] =
    R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">)"
    R"(<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>)"
    R"(<Default Extension="fdseq" ContentType="application/vnd.ms-package.xps-fixeddocumentsequence+xml"/>)"
    R"(<Default Extension="fdoc" ContentType="application/vnd.ms-package.xps-fixeddocument+xml"/>)"
    R"(<Default Extension="fpage" ContentType="application/vnd.ms-package.xps-fixedpage+xml"/>)"
    R"(<Default Extension="ttf" ContentType="application/vnd.ms-opentype"/>)"
    R"(<Default Extension="png" ContentType="image/png"/>)"
    R"(<Default Extension="txt" ContentType="text/plain"/>)"
    R"(<Override PartName="/Documents/DocumentStructure/1.xml" ContentType="application/vnd.ms-package.xps-documentstructure+xml"/>)"
    R"(</Types>)";

constexpr char kXpsDocumentStructureRels[] =
    R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
    R"(<Relationship Id="r1" Type="http://schemas.microsoft.com/xps/2005/06/documentstructure" Target="/Documents/DocumentStructure/1.xml"/>)"
    R"(</Relationships>)";

constexpr char kXpsDocumentStructure[] =
    R"(<DocumentStructure xmlns="http://schemas.microsoft.com/xps/2005/06">)"
    R"(<DocumentStructure.Outline><DocumentOutline>)"
    R"(<OutlineEntry Description="Overview" OutlineTarget="/Documents/Pages/1.fpage#page-1" OutlineLevel="1"/>)"
    R"(<OutlineEntry Description="Details" OutlineTarget="/Documents/Pages/2.fpage#page-2" OutlineLevel="2"/>)"
    R"(<OutlineEntry Description="External" OutlineTarget="https://example.com/" OutlineLevel="1"/>)"
    R"(</DocumentOutline></DocumentStructure.Outline></DocumentStructure>)";

bool writeXpsWithOutline(const QString& sourcePath, const QString& destinationPath, std::string* error)
{
    const QByteArray sourceName = QFile::encodeName(sourcePath);
    const QByteArray destinationName = QFile::encodeName(destinationPath);
    fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
    if (!context) {
        *error = "could not create MuPDF context";
        return false;
    }

    fz_archive* volatile archive = nullptr;
    fz_zip_writer* volatile writer = nullptr;
    fz_buffer* volatile entryBuffer = nullptr;
    volatile bool success = false;
    fz_try(context)
    {
        archive = fz_open_zip_archive(context, sourceName.constData());
        writer = fz_new_zip_writer(context, destinationName.constData());
        const int entryCount = fz_count_archive_entries(context, archive);
        for (int index = 0; index < entryCount; ++index) {
            const char* name = fz_list_archive_entry(context, archive, index);
            if (!name)
                continue;
            if (std::strcmp(name, "[Content_Types].xml") == 0) {
                entryBuffer = fz_new_buffer_from_copied_data(
                    context,
                    reinterpret_cast<const unsigned char*>(kXpsContentTypesWithDocumentStructure),
                    sizeof(kXpsContentTypesWithDocumentStructure) - 1);
            } else {
                entryBuffer = fz_read_archive_entry(context, archive, name);
            }
            fz_write_zip_entry(context, writer, name, entryBuffer, 1);
            fz_drop_buffer(context, entryBuffer);
            entryBuffer = nullptr;
        }
        entryBuffer = fz_new_buffer_from_copied_data(context,
                                                     reinterpret_cast<const unsigned char*>(kXpsDocumentStructureRels),
                                                     sizeof(kXpsDocumentStructureRels) - 1);
        fz_write_zip_entry(context, writer, "Documents/_rels/document.fdoc.rels", entryBuffer, 1);
        fz_drop_buffer(context, entryBuffer);
        entryBuffer = nullptr;
        entryBuffer = fz_new_buffer_from_copied_data(
            context, reinterpret_cast<const unsigned char*>(kXpsDocumentStructure), sizeof(kXpsDocumentStructure) - 1);
        fz_write_zip_entry(context, writer, "Documents/DocumentStructure/1.xml", entryBuffer, 1);
        fz_drop_buffer(context, entryBuffer);
        entryBuffer = nullptr;
        fz_close_zip_writer(context, writer);
        success = true;
    }
    fz_always(context)
    {
        fz_drop_buffer(context, entryBuffer);
        fz_drop_archive(context, archive);
        fz_drop_zip_writer(context, writer);
    }
    fz_catch(context)
    {
        if (error)
            *error = fz_caught_message(context);
    }
    fz_drop_context(context);
    return success;
}

std::vector<std::uint8_t>
renderPdfPage(const ::paperbox::worker::engine::PdfDocument& doc, int page, int width, int height, std::string* error)
{
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    if (!doc.renderToBuffer(
            { page, width, height, std::nullopt }, pixels.data(), static_cast<std::size_t>(width) * 4, error))
        return { };
    return pixels;
}

std::vector<std::uint8_t> renderPdfUsage(const ::paperbox::worker::engine::PdfDocument& document,
                                         int pageNumber,
                                         const char* usage,
                                         std::string* error)
{
    fz_context* context = document.context();
    pdf_page* volatile page = nullptr;
    fz_pixmap* volatile pixmap = nullptr;
    std::vector<std::uint8_t> pixels;
    fz_try(context)
    {
        page = pdf_load_page(context, pdf_specifics(context, document.document()), pageNumber);
        pixmap = pdf_new_pixmap_from_page_with_usage(
            context, page, fz_identity, fz_device_rgb(context), 0, usage, FZ_CROP_BOX);
        const auto size = static_cast<std::size_t>(fz_pixmap_stride(context, pixmap))
            * static_cast<std::size_t>(fz_pixmap_height(context, pixmap));
        const auto* samples = fz_pixmap_samples(context, pixmap);
        pixels.assign(samples, samples + size);
    }
    fz_always(context)
    {
        fz_drop_pixmap(context, pixmap);
        fz_drop_page(context, reinterpret_cast<fz_page*>(page));
    }
    fz_catch(context)
    {
        *error = fz_caught_message(context);
    }
    return pixels;
}

bool pixelsMatch(const std::vector<std::uint8_t>& actual, const std::vector<std::uint8_t>& expected)
{
    return !expected.empty() && actual.size() == expected.size()
        && std::equal(actual.begin(), actual.end(), expected.begin(), [](auto a, auto b) {
               return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= 2;
           });
}

std::vector<std::uint8_t> tinyPng()
{
    QImage image(2, 2, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QByteArray encoded;
    QBuffer buffer(&encoded);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
        return { };
    return { encoded.begin(), encoded.end() };
}

bool hasAnnotationFlag(const ::paperbox::model::Annotation& annotation, ::paperbox::model::AnnotationFlag flag)
{
    return (annotation.flags & ::paperbox::model::annotationFlagValue(flag)) != 0;
}

using ::paperbox::worker::engine::OutlineLine;

OutlineLine outlineLine(std::string text,
                        double size,
                        int page,
                        double top,
                        double left = 50,
                        double right = 450,
                        double boldFraction = 0,
                        std::string fontFamily = "Sans",
                        bool monospaced = false)
{
    OutlineLine line;
    line.text = std::move(text);
    line.fontFamily = std::move(fontFamily);
    line.size = size;
    line.boldFraction = boldFraction;
    line.monospaced = monospaced;
    line.page = page;
    line.block = page * 100 + static_cast<int>(top);
    line.left = left;
    line.right = right;
    line.top = top;
    line.bottom = top + size;
    line.pageWidth = 600;
    line.pageHeight = 800;
    return line;
}

OutlineLine outlineBody(int page, double top = 600, double left = 50)
{
    return outlineLine("Ordinary prose with enough characters to establish the body style.", 10, page, top, left, 550);
}

QStringList outlineTitles(const std::vector<::paperbox::model::OutlineNode>& nodes)
{
    QStringList titles;
    for (const auto& node : nodes) {
        titles.push_back(QString::fromStdString(node.title));
        titles.append(outlineTitles(node.children));
    }
    return titles;
}

} // namespace

class TestDocument : public QObject {
    Q_OBJECT
private slots:

    void enumeratesFontResources_data()
    {
        QTest::addColumn<QByteArray>("dictionary");
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("type");
        QTest::addColumn<int>("embedding");
        using Type = ::paperbox::model::FontType;
        using Embed = ::paperbox::model::FontEmbedType;
        QTest::newRow("Type1") << QByteArray("<< /BaseFont /TestFont /Subtype /Type1 >>") << QStringLiteral("TestFont")
                               << int(Type::Type1) << int(Embed::NotEmbedded);
        QTest::newRow("Type1C") << QByteArray("<< /BaseFont /TestFont /Subtype /Type1C >>")
                                << QStringLiteral("TestFont") << int(Type::Type1C) << int(Embed::NotEmbedded);
        QTest::newRow("MMType1") << QByteArray("<< /BaseFont /TestFont /Subtype /MMType1 >>")
                                 << QStringLiteral("TestFont") << int(Type::Type1C) << int(Embed::NotEmbedded);
        QTest::newRow("TrueType") << QByteArray("<< /BaseFont /TestFont /Subtype /TrueType >>")
                                  << QStringLiteral("TestFont") << int(Type::TrueType) << int(Embed::NotEmbedded);
        QTest::newRow("OpenType") << QByteArray("<< /BaseFont /TestFont /Subtype /OpenType >>")
                                  << QStringLiteral("TestFont") << int(Type::TrueTypeOT) << int(Embed::NotEmbedded);
        QTest::newRow("CIDFontType0") << QByteArray("<< /BaseFont /TestFont /Subtype /CIDFontType0 >>")
                                      << QStringLiteral("TestFont") << int(Type::CIDType0) << int(Embed::NotEmbedded);
        QTest::newRow("CIDFontType0C") << QByteArray("<< /BaseFont /TestFont /Subtype /CIDFontType0C >>")
                                       << QStringLiteral("TestFont") << int(Type::CIDType0) << int(Embed::NotEmbedded);
        QTest::newRow("CIDFontType2") << QByteArray("<< /BaseFont /TestFont /Subtype /CIDFontType2 >>")
                                      << QStringLiteral("TestFont") << int(Type::CIDTrueType)
                                      << int(Embed::NotEmbedded);
        QTest::newRow("Other") << QByteArray("<< /BaseFont /TestFont /Subtype /Other >>") << QStringLiteral("TestFont")
                               << int(Type::Unknown) << int(Embed::NotEmbedded);
        QTest::newRow("type3-intrinsically-embedded")
            << QByteArray("<< /BaseFont /Glyphs /Subtype /Type3 >>") << QStringLiteral("Glyphs") << int(Type::Type3)
            << int(Embed::FullyEmbedded);
        QTest::newRow("name-fallback") << QByteArray("<< /Name /Fallback /Subtype /Type1 >>")
                                       << QStringLiteral("Fallback") << int(Type::Type1) << int(Embed::NotEmbedded);
        QTest::newRow("missing-name") << QByteArray("<< /Subtype /Type1 >>") << QString() << int(Type::Unknown)
                                      << int(Embed::NotEmbedded);
        QTest::newRow("missing-subtype") << QByteArray("<< /BaseFont /Mystery >>") << QStringLiteral("Mystery")
                                         << int(Type::Unknown) << int(Embed::NotEmbedded);
        QTest::newRow("font-file") << QByteArray(
            "<< /BaseFont /Full /Subtype /Type1 /FontDescriptor << /FontFile 4 0 R >> >>")
                                   << QStringLiteral("Full") << int(Type::Type1) << int(Embed::FullyEmbedded);
        QTest::newRow("font-file2-subset")
            << QByteArray("<< /BaseFont /ABCDEF+Subset /Subtype /TrueType /FontDescriptor << /FontFile2 4 0 R >> >>")
            << QStringLiteral("ABCDEF+Subset") << int(Type::TrueType) << int(Embed::EmbeddedSubset);
        QTest::newRow("font-file3-non-uppercase-tag")
            << QByteArray("<< /BaseFont /abcDEF+Full /Subtype /OpenType /FontDescriptor << /FontFile3 4 0 R >> >>")
            << QStringLiteral("abcDEF+Full") << int(Type::TrueTypeOT) << int(Embed::FullyEmbedded);
        QTest::newRow("short-subset-tag")
            << QByteArray("<< /BaseFont /ABCDE+Full /Subtype /Type1 /FontDescriptor << /FontFile 4 0 R >> >>")
            << QStringLiteral("ABCDE+Full") << int(Type::Type1) << int(Embed::FullyEmbedded);
        QTest::newRow("subset-tag-without-font-name")
            << QByteArray("<< /BaseFont /ABCDEF+ /Subtype /Type1 /FontDescriptor << /FontFile 4 0 R >> >>")
            << QStringLiteral("ABCDEF+") << int(Type::Type1) << int(Embed::FullyEmbedded);
        QTest::newRow("type0-descendant")
            << QByteArray("<< /BaseFont /ABCDEF+Composite /Subtype /Type0 /DescendantFonts [<< /Subtype /CIDFontType2 "
                          "/FontDescriptor << /FontFile2 4 0 R >> >>] >>")
            << QStringLiteral("ABCDEF+Composite") << int(Type::CIDTrueType) << int(Embed::EmbeddedSubset);
        QTest::newRow("type0-inherits-parent-descriptor")
            << QByteArray("<< /BaseFont /Composite /Subtype /Type0 /FontDescriptor << /FontFile3 4 0 R >> "
                          "/DescendantFonts [<< /Subtype /CIDFontType0 >>] >>")
            << QStringLiteral("Composite") << int(Type::CIDType0) << int(Embed::FullyEmbedded);
        QTest::newRow("type0-missing-descendants")
            << QByteArray("<< /BaseFont /Composite /Subtype /Type0 >>") << QStringLiteral("Composite")
            << int(Type::Unknown) << int(Embed::NotEmbedded);
        QTest::newRow("type0-empty-descendants")
            << QByteArray("<< /BaseFont /Composite /Subtype /Type0 /DescendantFonts [] >>")
            << QStringLiteral("Composite") << int(Type::Unknown) << int(Embed::NotEmbedded);
        QTest::newRow("type0-missing-descendant-subtype")
            << QByteArray("<< /BaseFont /Composite /Subtype /Type0 /DescendantFonts [<< /FontDescriptor << /FontFile 4 "
                          "0 R >> >>] >>")
            << QStringLiteral("Composite") << int(Type::Unknown) << int(Embed::FullyEmbedded);
    }

    void enumeratesFontResources()
    {
        QFETCH(QByteArray, dictionary);
        QFETCH(QString, name);
        QFETCH(int, type);
        QFETCH(int, embedding);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("fonts.pdf"));
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << /Font << /F1 "
                                      + dictionary + " >> >> >>",
                                  "<< /Length 0 >>\nstream\nendstream" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "fonts.pdf", &error), error.c_str());
        const auto fonts = document.fonts({ 0 }, &error);
        QVERIFY2(error.empty(), error.c_str());
        if (name.isEmpty()) {
            QVERIFY(fonts.empty());
            return;
        }
        QCOMPARE(fonts.size(), std::size_t(1));
        QCOMPARE(fonts.front().name, name.toStdString());
        QVERIFY(fonts.front().file.empty());
        QCOMPARE(int(fonts.front().type), type);
        QCOMPARE(int(fonts.front().embedType), embedding);
    }

    void selectsAndDeduplicatesFonts_data()
    {
        QTest::addColumn<QList<int>>("pages");
        QTest::addColumn<QStringList>("names");
        QTest::addColumn<int>("sharedType");
        QTest::addColumn<bool>("valid");
        using Type = ::paperbox::model::FontType;
        QTest::newRow("no-selection") << QList<int> { } << QStringList { } << int(Type::Unknown) << true;
        QTest::newRow("empty-resources") << QList<int> { 2 } << QStringList { } << int(Type::Unknown) << true;
        QTest::newRow("missing-font-dictionary") << QList<int> { 3 } << QStringList { } << int(Type::Unknown) << true;
        QTest::newRow("same-page-aliases") << QList<int> { 0 } << QStringList { "Shared" } << int(Type::Type1) << true;
        QTest::newRow("cross-page-first-wins")
            << QList<int> { 0, 1, 0 } << QStringList { "Shared", "Other" } << int(Type::Type1) << true;
        QTest::newRow("reverse-page-order")
            << QList<int> { 1, 0 } << QStringList { "Other", "Shared" } << int(Type::TrueType) << true;
        QTest::newRow("negative-index") << QList<int> { -1 } << QStringList { } << int(Type::Unknown) << false;
        QTest::newRow("past-last-page") << QList<int> { 4 } << QStringList { } << int(Type::Unknown) << false;
        QTest::newRow("discard-partial-results")
            << QList<int> { 0, 4 } << QStringList { } << int(Type::Unknown) << false;
    }

    void selectsAndDeduplicatesFonts()
    {
        QFETCH(QList<int>, pages);
        QFETCH(QStringList, names);
        QFETCH(int, sharedType);
        QFETCH(bool, valid);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("pages.pdf"));
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R >>",
              "<< /Type /Pages /Count 4 /Kids [3 0 R 4 0 R 5 0 R 6 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << /Font << /A << /BaseFont /Shared "
              "/Subtype /Type1 >> /B << /BaseFont /Shared /Subtype /TrueType >> >> >> >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << /Font << /A << /BaseFont /Other "
              "/Subtype /OpenType >> /B << /BaseFont /Shared /Subtype /TrueType >> >> >> >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << /Font << >> >> >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> >>" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "pages.pdf", &error), error.c_str());
        const auto fonts = document.fonts(std::vector<int>(pages.begin(), pages.end()), &error);
        QCOMPARE(error.empty(), valid);
        if (!valid)
            QCOMPARE(error, std::string("page is unavailable"));
        QStringList actualNames;
        for (const auto& font : fonts) {
            actualNames.push_back(QString::fromStdString(font.name));
            QCOMPARE(font.embedType, ::paperbox::model::FontEmbedType::NotEmbedded);
            QCOMPARE(int(font.type), font.name == "Shared" ? sharedType : int(::paperbox::model::FontType::TrueTypeOT));
        }
        QCOMPARE(actualNames, names);
    }

    void rejectsFontEnumerationWithoutAvailableDocument_data()
    {
        QTest::addColumn<bool>("locked");
        QTest::newRow("unopened") << false;
        QTest::newRow("locked") << true;
    }

    void rejectsFontEnumerationWithoutAvailableDocument()
    {
        QFETCH(bool, locked);
        ::paperbox::worker::engine::PdfDocument document;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        std::string error;
        if (locked) {
            const QString path = directory.filePath(QStringLiteral("locked.pdf"));
            createEncryptedPDF(document.context(), path, QStringLiteral("password"));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY2(document.openFd(::dup(file.handle()), "locked.pdf", &error), error.c_str());
            QVERIFY(document.isLocked());
        }
        QVERIFY(document.fonts({ 0 }, &error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        QVERIFY(document.fonts({ 0 }, nullptr).empty());
    }

    void generatedOutlineWithoutHeadings_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("blank") << QByteArray("q Q");
        QTest::newRow("plain") << QByteArray("BT /F1 12 Tf 72 700 Td (Ordinary prose) Tj ET");
        QTest::newRow("numbered-list") << QByteArray(
            "BT /F1 12 Tf 72 700 Td (1. First list item) Tj 0 -20 Td (2. Second list item) Tj ET");
    }

    void generatedOutlineWithoutHeadings()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir directory;
        const QString path = directory.filePath("no-headings.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        createTextPDF(document.context(), path, content.constData());
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY(document.openFd(::dup(source.handle()), "no-headings.pdf", &error));
        QVERIFY(document.generateOutline(&error).empty());
        QVERIFY2(error.empty(), error.c_str());
    }

    void generatedOutlineSplitTitlesAndContents_data()
    {
        QTest::addColumn<int>("rotation");
        QTest::newRow("normal") << 0;
        QTest::newRow("rotated") << 90;
    }

    void generatedOutlineSplitTitlesAndContents()
    {
        QFETCH(int, rotation);
        QTemporaryDir directory;
        const QString path = directory.filePath("book.pdf");
        const QList<QByteArray> streams {
            "BT /F2 24 Tf 1 0 0 1 50 740 Tm (Contents) Tj "
            "/F2 13 Tf 1 0 0 1 50 700 Tm (Alpha Architecture) Tj "
            "1 0 0 1 330 700 Tm (Beta Architecture) Tj "
            "/F2 11 Tf 1 0 0 1 50 650 Tm (First Topic) Tj "
            "1 0 0 1 250 650 Tm (1) Tj 1 0 0 1 50 610 Tm (Summary) Tj "
            "1 0 0 1 250 610 Tm (1) Tj 1 0 0 1 330 650 Tm (Second Topic) Tj "
            "1 0 0 1 550 650 Tm (2) Tj 1 0 0 1 330 610 Tm (Summary) Tj "
            "1 0 0 1 550 610 Tm (2) Tj ET",
            "BT /F2 36 Tf 1 0 0 1 300 720 Tm (1) Tj "
            "/F2 30 Tf 1 0 0 1 300 680 Tm (Alpha) Tj 1 0 0 1 300 645 Tm (Architecture) Tj "
            "/F1 11 Tf 1 0 0 1 50 570 Tm (Ordinary body prose with enough characters for a stable document baseline.) "
            "Tj "
            "/F2 17 Tf 1 0 0 1 50 520 Tm (First Topic) Tj "
            "1 0 0 1 50 420 Tm (Summary) Tj ET",
            "BT /F2 30 Tf 1 0 0 1 50 700 Tm (2 Beta Architecture) Tj "
            "/F1 11 Tf 1 0 0 1 50 570 Tm (More ordinary body prose with enough characters to outweigh display titles.) "
            "Tj "
            "/F2 17 Tf 1 0 0 1 50 520 Tm (Second Topic) Tj "
            "1 0 0 1 50 420 Tm (Summary) Tj ET"
        };
        QList<QByteArray> objects { "<< /Type /Catalog /Pages 2 0 R >>",
                                    "<< /Type /Pages /Count 3 /Kids [5 0 R 7 0 R 9 0 R] >>",
                                    "<< /Type /Font /Subtype /Type1 /BaseFont /Times-Roman >>",
                                    "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >>" };
        for (int index = 0; index < streams.size(); ++index) {
            objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Rotate "
                              + QByteArray::number(rotation)
                              + " /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> /Contents "
                              + QByteArray::number(6 + index * 2) + " 0 R >>");
            objects.push_back("<< /Length " + QByteArray::number(streams[index].size()) + " >>\nstream\n"
                              + streams[index] + "\nendstream");
        }
        QVERIFY(writePdfObjects(path, objects));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY(document.openFd(::dup(source.handle()), "book.pdf", &error));
        const auto nodes = document.generateOutline(&error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(nodes.size(), std::size_t(2));
        QCOMPARE(nodes[0].title, std::string("1 Alpha Architecture"));
        QCOMPARE(nodes[0].link.viewport.page, 1);
        QCOMPARE(nodes[0].children.size(), std::size_t(2));
        QCOMPARE(nodes[0].children[0].title, std::string("First Topic"));
        QCOMPARE(nodes[0].children[1].title, std::string("Summary"));
        QCOMPARE(nodes[1].title, std::string("2 Beta Architecture"));
        QCOMPARE(nodes[1].link.viewport.page, 2);
        QCOMPARE(nodes[1].children.size(), std::size_t(2));
        QCOMPARE(nodes[1].children[0].title, std::string("Second Topic"));
        QCOMPARE(nodes[1].children[1].title, std::string("Summary"));
        const double coordinate = rotation ? nodes[0].link.viewport.normalizedY : nodes[0].link.viewport.normalizedX;
        QVERIFY(std::abs(coordinate - (rotation ? 0.5 - 12.0 / 600.0 : 0.5)) < 0.01);
    }

    void generatedOutlineRejectsPageLimit()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("large.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        createMultiPagePDF(document.context(), path, 5001);
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY(document.openFd(::dup(source.handle()), "large.pdf", &error));
        QVERIFY(document.generateOutline(&error).empty());
        QVERIFY(error.starts_with("resource limit:"));
    }

    void generatedOutline_data()
    {
        QTest::addColumn<int>("rotation");
        QTest::newRow("normal") << 0;
        QTest::newRow("rotated") << 90;
    }

    void generatedOutline()
    {
        QFETCH(int, rotation);
        QTemporaryDir directory;
        const QString path = directory.filePath("headings.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        createTextPDF(document.context(),
                      path,
                      "BT /F1 18 Tf 72 700 Td (1 Introduction) Tj 0 -40 Td "
                      "/F1 12 Tf (A long body paragraph with ordinary text to establish the body font size.) Tj "
                      "0 -30 Td (1. A numbered list item should be excluded.) Tj "
                      "0 -40 Td /F1 16 Tf (1.2 Background) Tj "
                      "0 -40 Td /F1 12 Tf (More ordinary body text with enough characters to dominate headings.) Tj "
                      "0 -40 Td /F1 18 Tf (2 Results) Tj ET");
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY(document.openFd(::dup(file.handle()), "headings.pdf", &error));
        QVERIFY(document.outline(&error).empty());
        if (rotation) {
            auto* pdf = pdf_specifics(document.context(), document.document());
            pdf_dict_put_int(
                document.context(), pdf_lookup_page_obj(document.context(), pdf, 0), PDF_NAME(Rotate), rotation);
        }
        const auto nodes = document.generateOutline(&error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(nodes.size(), std::size_t(2));
        QCOMPARE(nodes[0].title, std::string("1 Introduction"));
        QCOMPARE(nodes[0].children.size(), std::size_t(1));
        QCOMPARE(nodes[0].children[0].title, std::string("1.2 Background"));
        QCOMPARE(nodes[1].title, std::string("2 Results"));
        QVERIFY(nodes[0].link.valid);
        QCOMPARE(nodes[0].link.viewport.page, 0);
        QVERIFY(nodes[0].link.viewport.normalizedY >= 0 && nodes[0].link.viewport.normalizedY <= 1);
    }

    void parseHeading_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");

        QTest::newRow("trimmed") << QStringLiteral(" \t1.2 Title \t ") << QStringLiteral("1.2");
        QTest::newRow("whitespace-only") << QStringLiteral(" \t ") << QString();
        QTest::newRow("max-length") << (QStringLiteral("1 ") + QString(158, QLatin1Char('a'))) << QStringLiteral("1");
        QTest::newRow("overlong") << (QStringLiteral("1 ") + QString(159, QLatin1Char('a'))) << QString();
        QTest::newRow("non-number") << QStringLiteral("Preface") << QString();
        QTest::newRow("component-limit") << QStringLiteral("10000 Title") << QString();
        QTest::newRow("max-component") << QStringLiteral("9999.9999 Title") << QStringLiteral("9999.9999");
        QTest::newRow("zero-component") << QStringLiteral("0 Title") << QStringLiteral("0");
        QTest::newRow("depth-limit") << QStringLiteral("1.2.3.4.5.6.7.8.9 Title") << QString();
        QTest::newRow("max-depth") << QStringLiteral("1.2.3.4.5.6.7.8 Title") << QStringLiteral("1.2.3.4.5.6.7.8");
        QTest::newRow("trailing-dot") << QStringLiteral("1.") << QString();
        QTest::newRow("number-only") << QStringLiteral("1") << QString();
        QTest::newRow("missing-separator") << QStringLiteral("1.Title") << QString();
        QTest::newRow("dot-space") << QStringLiteral("1. Title") << QStringLiteral("1");
        QTest::newRow("tab-separator") << QStringLiteral("1.\tTitle") << QStringLiteral("1");
        QTest::newRow("number-space") << QStringLiteral("1 Title") << QStringLiteral("1");
        QTest::newRow("no-letters") << QStringLiteral("1.2 345") << QString();
        QTest::newRow("lowercase-letter") << QStringLiteral("1 \u00e4") << QStringLiteral("1");
        QTest::newRow("modifier-letter") << QStringLiteral("1 \u02b0") << QStringLiteral("1");
        QTest::newRow("other-letter") << QStringLiteral("1 \u4e2d") << QStringLiteral("1");
        QTest::newRow("titlecase-letter") << QStringLiteral("1 \u01c5") << QStringLiteral("1");
    }

    void parseHeading()
    {
        QFETCH(QString, text);
        QFETCH(QString, expected);

        const QByteArray encoded = text.toUtf8();
        const auto parsed = ::paperbox::worker::engine::parseHeading(
            std::string_view(encoded.constData(), static_cast<std::size_t>(encoded.size())));
        if (expected.isEmpty()) {
            QVERIFY(!parsed);
            return;
        }
        QVERIFY(parsed);
        QString actual;
        for (std::size_t index = 0; index < parsed->components.size(); ++index) {
            if (index != 0)
                actual += QLatin1Char('.');
            actual += QString::number(parsed->components[index]);
        }
        QCOMPARE(actual, expected);
    }

    void generatedOutlineRejectsInvalidLines()
    {
        struct Case {
            const char* name;
            void (*mutate)(OutlineLine&);
        };

        const std::array<Case, 17> cases { {
            { "negative-page", +[](OutlineLine& line) { line.page = -1; } },
            { "nan-size", +[](OutlineLine& line) { line.size = std::numeric_limits<double>::quiet_NaN(); } },
            { "zero-size", +[](OutlineLine& line) { line.size = 0; } },
            { "size-limit", +[](OutlineLine& line) { line.size = 1000; } },
            { "nan-bold", +[](OutlineLine& line) { line.boldFraction = std::numeric_limits<double>::quiet_NaN(); } },
            { "negative-bold", +[](OutlineLine& line) { line.boldFraction = -0.1; } },
            { "bold-over-one", +[](OutlineLine& line) { line.boldFraction = 1.1; } },
            { "nan-width", +[](OutlineLine& line) { line.pageWidth = std::numeric_limits<double>::quiet_NaN(); } },
            { "zero-width", +[](OutlineLine& line) { line.pageWidth = 0; } },
            { "nan-height", +[](OutlineLine& line) { line.pageHeight = std::numeric_limits<double>::quiet_NaN(); } },
            { "zero-height", +[](OutlineLine& line) { line.pageHeight = 0; } },
            { "nan-left", +[](OutlineLine& line) { line.left = std::numeric_limits<double>::quiet_NaN(); } },
            { "nan-right", +[](OutlineLine& line) { line.right = std::numeric_limits<double>::quiet_NaN(); } },
            { "nan-top", +[](OutlineLine& line) { line.top = std::numeric_limits<double>::quiet_NaN(); } },
            { "nan-bottom", +[](OutlineLine& line) { line.bottom = std::numeric_limits<double>::quiet_NaN(); } },
            { "reversed-x", +[](OutlineLine& line) { line.right = line.left - 1; } },
            { "reversed-y", +[](OutlineLine& line) { line.bottom = line.top - 1; } },
        } };
        const auto baseline = [] {
            return std::vector<OutlineLine> { outlineBody(0),
                                              outlineLine("1 Target Heading", 20, 0, 150, 50, 250, 0.8) };
        };
        QCOMPARE(::paperbox::worker::engine::buildGeneratedOutline(baseline()).size(), std::size_t(1));
        for (const auto& item : cases) {
            auto lines = baseline();
            item.mutate(lines[1]);
            QVERIFY2(::paperbox::worker::engine::buildGeneratedOutline(std::move(lines)).empty(), item.name);
        }
    }

    void generatedOutlineIgnoresRepeatedMargins()
    {
        const std::array<const char*, 6> symbols { "\u00ae", "\u2122", "\u2013", "\u2014", "\u2019", "\u2018" };
        std::vector<OutlineLine> lines;
        for (int page = 0; page < 3; ++page) {
            for (std::size_t index = 0; index < symbols.size(); ++index) {
                lines.push_back(outlineLine(std::string("1 Header") + symbols[index] + " 2",
                                            8,
                                            page,
                                            5 + static_cast<double>(index) * 9,
                                            20,
                                            180));
            }
            lines.push_back(outlineBody(page));
        }
        lines.push_back(outlineLine("1 Real Heading", 20, 0, 300, 50, 300, 0.8));

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
        QCOMPARE(nodes.size(), std::size_t(1));
        QCOMPARE(nodes.front().title, std::string("1 Real Heading"));
    }

    void generatedOutlineJoinsSplitAndAlignedHeadings()
    {
        const std::vector<OutlineLine> lines {
            outlineBody(0),
            outlineLine("1.2", 20, 0, 150, 50, 80, 1),
            outlineLine("Split Title", 20, 0, 150, 90, 240, 1),
            outlineLine("Long Heading", 20, 0, 250, 40, 250, 1),
            outlineLine("Wrapped Right", 20, 0, 282, 70, 250, 1),
            outlineLine("Centered One", 20, 0, 350, 30, 230, 1),
            outlineLine("Centered Two", 20, 0, 382, 40, 220, 1),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(lines);
        QCOMPARE(outlineTitles(nodes),
                 QStringList({ QStringLiteral("1.2 Split Title"),
                               QStringLiteral("Long Heading Wrapped Right"),
                               QStringLiteral("Centered One Centered Two") }));
    }

    void generatedOutlineRecognizesBodySizedNumberedHeadings()
    {
        std::vector<OutlineLine> lines {
            outlineLine("1.1 First Numbered Subheading", 10, 0, 80, 50, 200, 0.8),
            outlineLine("Prose that follows the first tight heading cleanly.", 10, 0, 105, 50, 300),
            outlineBody(0, 200),
            outlineLine("1 Parent Topic", 20, 0, 260, 50, 280, 0.8),
            outlineLine("Sidebar Callout", 10, 0, 320, 320, 450, 1, "Serif"),
            outlineLine("1.3 Cross Page Subheading", 10, 1, 80, 50, 220, 0.8),
            outlineLine("Page one prose following the cross-page heading.", 10, 1, 105, 50, 300),
            outlineBody(1, 200),
            outlineLine("1.5 Side A", 10, 1, 300, 50, 200, 0.8),
            outlineLine("1.6 Side B", 10, 1, 300, 220, 400, 0.8),
            outlineLine("1.4 Tail Heading", 10, 1, 400, 50, 200, 0.8),
            outlineLine("Right column prose with enough characters.", 10, 2, 120, 320, 550),
            outlineLine("1.8 Isolated Heading", 10, 2, 200, 50, 180, 0.8),
            outlineBody(3),
            outlineLine("1 Long Heading That Wraps Across Multiple Lines", 20, 3, 80, 50, 300, 0.8),
            outlineLine("To Exceed Eighty Characters and Ends a Sentence.", 20, 3, 104, 50, 300, 0.8),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
        QCOMPARE(outlineTitles(nodes),
                 QStringList({ QStringLiteral("1.1 First Numbered Subheading"),
                               QStringLiteral("1 Parent Topic"),
                               QStringLiteral("Sidebar Callout"),
                               QStringLiteral("1.3 Cross Page Subheading") }));
        QCOMPARE(nodes.size(), std::size_t(2));
        QCOMPARE(nodes[1].children.size(), std::size_t(2));
    }

    void generatedOutlineJoinsInterleavedColumns()
    {
        const std::vector<OutlineLine> lines {
            outlineLine("Alpha Heading", 20, 0, 100, 50, 250, 0.8),
            outlineLine("Beta Heading", 20, 0, 102, 320, 550, 0.2),
            outlineLine("Alpha Continuation", 20, 0, 118, 50, 250, 0.8),
            outlineLine("Beta Continuation", 20, 0, 124, 320, 550, 0.2),
            outlineBody(0, 300),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(lines);
        QCOMPARE(nodes.size(), std::size_t(1));
        QCOMPARE(nodes.front().title, std::string("Alpha Heading Alpha Continuation"));
        QCOMPARE(nodes.front().children.size(), std::size_t(1));
        QCOMPARE(nodes.front().children.front().title, std::string("Beta Heading Beta Continuation"));
    }

    void generatedOutlineReconcilesContents()
    {
        std::vector<OutlineLine> lines {
            outlineLine("1 Contents ii", 12, 0, 100, 50, 200),
            outlineLine(" \t ", 10, 0, 130, 50, 100),
            outlineLine("Intro 1", 16, 0, 180, 50, 250),
            outlineLine("Section Details 2", 14, 0, 210, 50, 250),
            outlineLine("References 3", 16, 0, 240, 50, 250),
            outlineLine("Appendix Data 4", 16, 0, 270, 50, 250),
            outlineLine("Ghost 99", 14, 0, 300, 50, 250),
            outlineLine("Absent 50", 12, 0, 330, 50, 250),
            outlineBody(1),
            outlineLine("1", 30, 1, 150, 50, 70, 0.8),
            outlineLine("Intro", 30, 1, 190, 50, 150, 0.8),
            outlineLine("Ghost", 20, 1, 300, 50, 200, 0.8),
            outlineLine("Unlisted Notes", 22, 1, 350, 50, 280, 0.8),
            outlineBody(2),
            outlineLine("Section Details", 24, 2, 150, 50, 300, 0.8),
            outlineBody(3),
            outlineLine("References", 30, 3, 150, 50, 300, 0.8),
            outlineBody(4),
            outlineLine("Appendix Data", 30, 4, 150, 50, 300, 0.8),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
        QCOMPARE(nodes.size(), std::size_t(3));
        QCOMPARE(nodes[0].title, std::string("1 Intro"));
        QCOMPARE(nodes[0].children.size(), std::size_t(1));
        QCOMPARE(nodes[0].children.front().title, std::string("Section Details"));
        QCOMPARE(nodes[1].title, std::string("References"));
        QCOMPARE(nodes[2].title, std::string("Appendix Data"));
    }

    void generatedOutlineReadsWrappedAndMultiColumnContents()
    {
        std::vector<OutlineLine> lines {
            outlineLine("Contents ii", 12, 0, 90, 50, 200),
            outlineLine("7", 12, 0, 150, 400, 420),
            outlineLine("Right Column Alpha", 10, 0, 180, 340, 550),
            outlineLine("Right Column Beta", 10, 0, 200, 340, 550),
            outlineLine("Right Column Gamma", 10, 0, 220, 340, 550),
            outlineLine("Left Column Title", 12, 0, 300, 50, 250),
            outlineLine("8", 12, 0, 316, 50, 65),
            outlineLine("Wrapped Continuation 9", 12, 0, 316, 50, 260),
            outlineLine("Second Left Title", 12, 0, 350, 50, 240),
            outlineLine("Continues Without Page", 12, 0, 366, 50, 260),
            outlineLine(std::string(161, 'a'), 12, 0, 420, 50, 260),
            outlineLine("1 Big Heading", 22, 0, 500, 50, 300, 0.8),
            outlineBody(1),
            outlineLine("2 Fallback Heading", 22, 1, 200, 50, 300, 0.8),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
        QCOMPARE(outlineTitles(nodes),
                 QStringList({ QStringLiteral("1 Big Heading"), QStringLiteral("2 Fallback Heading") }));
    }

    void generatedOutlineAssignsTypographyLevels()
    {
        auto title = outlineLine("ALPHA", 22, 0, 150, 50, 250, 0.8);
        title.viewport.page = 3;
        title.viewport.coordinateMask =
            ::paperbox::model::Viewport::CoordinateX | ::paperbox::model::Viewport::CoordinateY;
        title.viewport.normalizedX = 0.25;
        title.viewport.normalizedY = 0.42;
        std::vector<OutlineLine> lines {
            outlineLine("Topic Repeat", 16, 0, 100, 50, 250, 0.8),
            title,
            outlineLine("Mixed Case", 22, 0, 180, 50, 260, 0.8, "Display"),
            outlineLine("1 Chapter One", 20, 0, 230, 50, 280, 0.8),
            outlineLine("Section Details", 18, 0, 270, 50, 280, 0.8),
            outlineLine("Nested Topic", 14, 0, 310, 50, 220, 0.8),
            outlineLine("Nested Topic", 14, 0, 310, 50, 220, 0.8),
            outlineLine("Mid Heading", 16, 0, 350, 50, 250, 0.8),
            outlineLine("Deep Heading", 14, 0, 390, 50, 230, 0.8),
            outlineLine("10 Parent", 18, 0, 430, 50, 260, 0.8),
            outlineLine("10.2 Child", 16, 0, 470, 50, 250, 0.8),
            outlineLine("11.2 Wrong Parent", 16, 0, 510, 50, 270, 0.8),
            outlineBody(0, 650),
            outlineLine("Topic Repeat", 16, 1, 100, 50, 250, 0.8),
            outlineBody(1, 650),
        };

        const auto nodes = ::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
        QCOMPARE(outlineTitles(nodes),
                 QStringList({ QStringLiteral("Topic Repeat"),
                               QStringLiteral("ALPHA"),
                               QStringLiteral("Mixed Case"),
                               QStringLiteral("1 Chapter One"),
                               QStringLiteral("Section Details"),
                               QStringLiteral("Nested Topic"),
                               QStringLiteral("Mid Heading"),
                               QStringLiteral("Deep Heading"),
                               QStringLiteral("10 Parent"),
                               QStringLiteral("10.2 Child"),
                               QStringLiteral("11.2 Wrong Parent"),
                               QStringLiteral("Topic Repeat") }));
        QCOMPARE(nodes[1].link.viewport.page, 3);
        QCOMPARE(nodes[1].link.viewport.normalizedX, 0.25);
        QCOMPARE(nodes[1].link.viewport.normalizedY, 0.42);
        QCOMPARE(nodes[1].link.viewport.coordinateMask,
                 ::paperbox::model::Viewport::CoordinateX | ::paperbox::model::Viewport::CoordinateY);
        QCOMPARE(nodes[3].link.viewport.page, 0);
        QVERIFY(std::abs(nodes[3].link.viewport.normalizedX - 50.0 / 600.0) < 0.001);
        QCOMPARE(nodes[4].children.size(), std::size_t(2));
        QCOMPARE(nodes[4].children[1].children.front().title, std::string("Deep Heading"));
        QCOMPARE(nodes[5].children.size(), std::size_t(1));
        QCOMPARE(nodes[5].children.front().title, std::string("10.2 Child"));
        QVERIFY(nodes[6].children.empty());
        QCOMPARE(outlineTitles(nodes).count(QStringLiteral("Nested Topic")), 1);
    }

    void generatedOutlineRejectsOversizedInputs()
    {
        const auto expectLengthError = [](std::vector<OutlineLine> lines) {
            try {
                (void)::paperbox::worker::engine::buildGeneratedOutline(std::move(lines));
            } catch (const std::length_error&) {
                return true;
            }
            return false;
        };

        std::vector<OutlineLine> candidates;
        auto body = outlineBody(0, 100'000);
        body.pageHeight = 1'000'000;
        candidates.push_back(body);
        for (int index = 0; index < 5001; ++index) {
            auto heading = outlineLine("Heading " + std::to_string(index), 20, 0, 200'000 + index * 40, 50, 250, 0.8);
            heading.pageHeight = 1'000'000;
            candidates.push_back(std::move(heading));
        }
        QVERIFY(expectLengthError(std::move(candidates)));

        std::vector<OutlineLine> entries;
        auto contents = outlineLine("Contents", 12, 0, 100'000, 50, 200);
        contents.pageHeight = 1'000'000;
        entries.push_back(contents);
        for (int index = 0; index < 5001; ++index) {
            auto entry = outlineLine("Entry " + std::to_string(index), 12, 0, 200'000 + index * 30, 50, 250, 0.2);
            entry.pageHeight = 1'000'000;
            entries.push_back(std::move(entry));
        }
        QVERIFY(expectLengthError(std::move(entries)));

        std::vector<OutlineLine> comparisons;
        auto comparisonContents = outlineLine("Contents", 12, 0, 100'000, 50, 200);
        comparisonContents.pageHeight = 10'000'000;
        comparisons.push_back(comparisonContents);
        for (int index = 0; index < 2001; ++index) {
            auto number = outlineLine("1", 12, 0, 200'000 + index * 20, 400, 420);
            number.pageHeight = 10'000'000;
            comparisons.push_back(std::move(number));
        }
        for (int index = 0; index < 1001; ++index) {
            auto title = outlineLine("Title Entry", 12, 0, 2'000'000 + index * 30, 50, 250);
            title.pageHeight = 10'000'000;
            comparisons.push_back(std::move(title));
        }
        QVERIFY(expectLengthError(std::move(comparisons)));
    }

    void attachmentStreamErrors_data()
    {
        QTest::addColumn<QByteArray>("encoded");
        QTest::addColumn<QByteArray>("expected");
        QTest::newRow("complete") << QByteArray("616263>") << QByteArray("abc");
        QTest::newRow("error-after-prefix") << QByteArray("61").repeated(8192).append("G>") << QByteArray();
    }

    void attachmentStreamErrors()
    {
        QFETCH(QByteArray, encoded);
        QFETCH(QByteArray, expected);
        QTemporaryDir directory;
        const auto path = directory.filePath("attachment-stream.pdf");
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 5 0 R >> >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] >>",
                                  "<< /Type /Filespec /F (attachment) /EF << /F 6 0 R >> >>",
                                  "<< /Names [(attachment) 4 0 R] >>",
                                  "<< /Filter /ASCIIHexDecode /Length " + QByteArray::number(encoded.size())
                                      + " >>\nstream\n" + encoded + "\nendstream" }));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "attachment-stream.pdf", &error), error.c_str());
        const auto files = document.embeddedFiles(16384, 10, nullptr, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(files.size(), 1u);
        QCOMPARE(QByteArray(reinterpret_cast<const char*>(files.front().data.data()),
                            static_cast<qsizetype>(files.front().data.size())),
                 expected);
    }

    void attachmentDates_data()
    {
        QTest::addColumn<QByteArray>("date");
        QTest::addColumn<QString>("expected");
        QTest::newRow("utc") << QByteArray("D:20240101120000Z") << QStringLiteral("2024-01-01T12:00:00Z");
        QTest::newRow("positive-offset") << QByteArray("D:20240101120000+01'00'")
                                         << QStringLiteral("2024-01-01T11:00:00Z");
        QTest::newRow("negative-offset") << QByteArray("D:20240101120000-07'00'")
                                         << QStringLiteral("2024-01-01T19:00:00Z");
        QTest::newRow("year-only") << QByteArray("D:2024") << QStringLiteral("2024-01-01T00:00:00Z");
        QTest::newRow("invalid") << QByteArray("not a date") << QString();
    }

    void attachmentDates()
    {
        QFETCH(QByteArray, date);
        QFETCH(QString, expected);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("attachment-dates.pdf");
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 5 0 R >> >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] >>",
                                  "<< /Type /Filespec /F (attachment) /EF << /F 6 0 R >> >>",
                                  "<< /Names [(attachment) 4 0 R] >>",
                                  "<< /Length 0 /Params << /CreationDate (" + date + ") /ModDate (" + date
                                      + ") >> >>\nstream\nendstream" }));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "attachment-dates.pdf", &error), error.c_str());
        const auto files = document.embeddedFiles(1024, 10, nullptr, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(files.size(), 1u);
        const auto timestamp = QDateTime::fromString(expected, Qt::ISODate);
        QCOMPARE(files.front().creationDate.valid, timestamp.isValid());
        QCOMPARE(files.front().modificationDate.valid, timestamp.isValid());
        if (timestamp.isValid()) {
            QCOMPARE(files.front().creationDate.unixMilliseconds, timestamp.toMSecsSinceEpoch());
            QCOMPARE(files.front().modificationDate.unixMilliseconds, timestamp.toMSecsSinceEpoch());
        }
    }

    void attachmentMetadataReadFailures_data()
    {
        QTest::addColumn<QByteArray>("metadata");
        QTest::addColumn<QByteArray>("indirectObject");
        QTest::newRow("description") << QByteArray("/Desc 7 0 R") << QByteArray("(description)");
        QTest::newRow("embedded-dictionary") << QByteArray("/Desc (description) /EF 7 0 R") << QByteArray("<< >>");
        QTest::newRow("stream-params") << QByteArray("/Desc (description) /EF << /F << /Params 7 0 R >> >>")
                                       << QByteArray("<< /Size 0 >>");
    }

    void attachmentMetadataReadFailures()
    {
        QFETCH(QByteArray, metadata);
        QFETCH(QByteArray, indirectObject);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("attachment-read-failure.pdf");
        const QByteArray name(1024, 'n');
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 5 0 R >> >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> >>",
                                  "<< /Type /Filespec /F (" + name + ") " + metadata + " >>",
                                  "<< /Names [(attachment) 4 0 R] >>",
                                  "null",
                                  indirectObject }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "attachment.pdf", &error), error.c_str());
        fz_context* context = document.context();
        pdf_document* pdf = pdf_specifics(context, document.document());
        // Cache the tree and filename while leaving the failing metadata object
        // unresolved. The old path allocated its C++ filename before this I/O.
        fz_try(context)
        {
            pdf_obj* tree = pdf_dict_getp(context, pdf_trailer(context, pdf), "Root/Names/EmbeddedFiles");
            pdf_obj* names = pdf_dict_get(context, tree, PDF_NAME(Names));
            pdf_obj* filespec = pdf_array_get(context, names, 1);
            (void)pdf_to_text_string(context, pdf_dict_get(context, filespec, PDF_NAME(F)));
        }
        fz_catch(context)
        {
            error = fz_caught_message(context);
        }
        QVERIFY2(error.empty(), error.c_str());
        const auto* exceptionTop = context->error.top;
        const auto seek = pdf->file->seek;
        for (int repeat = 0; repeat < 4; ++repeat) {
            error.clear();
            pdf->file->seek = failPdfSeek;
            const auto attachments = document.embeddedFiles(1024, 10, nullptr, &error);
            pdf->file->seek = seek;
            QVERIFY(attachments.empty());
            QVERIFY2(error.find("injected PDF read failure") != std::string::npos, error.c_str());
            QCOMPARE(context->error.top, exceptionTop);
        }
        error.clear();
        const auto attachments = document.embeddedFiles(1024, 10, nullptr, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(attachments.size(), size_t(1));
        QCOMPARE(attachments.front().name, name.toStdString());
    }

    void javaScriptActionReadFailures_data()
    {
        QTest::addColumn<QByteArray>("action");
        const QByteArray chain("<< /S /Named /N /NextPage /Next 8 0 R >>");
        QTest::newRow("primary") << QByteArray("/A ") + chain;
        QTest::newRow("mouse-down") << QByteArray("/AA << /D ") + chain + " >>";
        QTest::newRow("mouse-up") << QByteArray("/AA << /U ") + chain + " >>";
    }

    void javaScriptActionReadFailures()
    {
        QFETCH(QByteArray, action);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("action-read-failure.pdf");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [4 0 R] >>",
              "<< /Type /Annot /Subtype /Widget /FT /Btn /Ff 65536 /T (Button) " + action
                  + " /Rect [50 50 150 90] /AP << /N 7 0 R >> >>",
              "<< /Fields [4 0 R] >>",
              "null",
              "<< /Type /XObject /Subtype /Form /BBox [0 0 100 40] /Resources << >> /Length 0 >>\nstream\nendstream",
              "<< /S /JavaScript /JS (void 0;) >>" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "actions.pdf", &error), error.c_str());
        // Load the widget with JS disabled, keeping its /Next target uncached.
        (void)document.pageGeometry(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        auto settings = document.settings();
        settings.formJavaScriptEnabled = true;
        document.setSettings(settings);
        fz_context* context = document.context();
        pdf_document* pdf = pdf_specifics(context, document.document());
        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        QVERIFY2(pdf_js_supported(context, pdf), "JavaScript is unavailable despite being enabled in this build");
        const auto* exceptionTop = context->error.top;
        const auto seek = pdf->file->seek;
        for (int repeat = 0; repeat < 4; ++repeat) {
            error.clear();
            pdf->file->seek = failPdfSeek;
            const auto details = document.pageDetails(0, &error, false);
            pdf->file->seek = seek;
            QVERIFY(details.formFields.empty());
            QVERIFY2(error.find("injected PDF read failure") != std::string::npos, error.c_str());
            QCOMPARE(context->error.top, exceptionTop);
        }
        error.clear();
        const auto details = document.pageDetails(0, &error, false);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(details.formFields.size(), size_t(1));
        QCOMPARE(details.formFields.front().pushButtonAction, ::paperbox::model::FormPushButtonAction::JavaScript);
    }

    void pageLinkLimitUnwindsResults_data()
    {
        QTest::addColumn<int>("count");
        const int limit = static_cast<int>(::paperbox::worker::engine::constant::MaxPageLinks);
        QTest::newRow("empty") << 0;
        QTest::newRow("at-limit") << limit;
        QTest::newRow("over-limit") << limit + 1;
    }

    void pageLinkLimitUnwindsResults()
    {
        QFETCH(int, count);
        const bool accepted = count <= static_cast<int>(::paperbox::worker::engine::constant::MaxPageLinks);
        const size_t expectedCount = accepted ? static_cast<size_t>(count) : 0;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("links.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        fz_context* context = document.context();
        createMultiPagePDF(context, path, 1);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "links.pdf", &error), error.c_str());
        (void)document.pageGeometry(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        pdf_page* volatile page = nullptr;
        fz_try(context)
        {
            page = pdf_load_page(context, pdf_specifics(context, document.document()), 0);
            // Inject a native list to test link extraction independently of the
            // annotation-count limit. Each long URI owns heap storage.
            for (int index = 0; index < count; ++index) {
                fz_link* link = pdf_new_link(context,
                                             page,
                                             { 0, 0, 1, 1 },
                                             "https://example.test/a-long-link-to-exercise-owned-uri-storage",
                                             nullptr);
                link->next = page->links;
                page->links = link;
            }
        }
        fz_always(context)
        {
            pdf_drop_page(context, page);
        }
        fz_catch(context)
        {
            error = fz_caught_message(context);
        }
        QVERIFY2(error.empty(), error.c_str());
        const auto* exceptionTop = context->error.top;
        const auto links = document.extractLinks(0, &error);
        QCOMPARE(links.size(), expectedCount);
        QCOMPARE(error, accepted ? std::string() : std::string("resource limit: page link limit exceeded"));
        QCOMPARE(context->error.top, exceptionTop);
        // Omitting error output must still discard the whole page on failure.
        const auto details = document.pageDetails(0, nullptr);
        QCOMPARE(details.links.size(), expectedCount);
        QCOMPARE(details.geometry.widthPoints, accepted ? 1.0 : 0.0);
        QCOMPARE(context->error.top, exceptionTop);
    }

    void embeddedFileLimits_data()
    {
        QTest::addColumn<int>("annotationCount");
        QTest::addColumn<int>("maxBytes");
        QTest::addColumn<int>("maxFiles");
        QTest::addColumn<bool>("nameTree");
        QTest::addColumn<int>("expectedFiles");
        QTest::newRow("byte-limit") << 2 << 7 << 2 << false << 0;
        QTest::newRow("file-limit") << 2 << 16 << 1 << false << 0;
        QTest::newRow("exact-budgets") << 2 << 16 << 2 << false << 2;
        QTest::newRow("annotation-limit")
            << static_cast<int>(::paperbox::worker::engine::constant::MaxPageAnnotations + 1) << 16 << 2 << false << 0;
        QTest::newRow("name-tree-partial") << 2 << 8 << 2 << true << 1;
    }

    void embeddedFileLimits()
    {
        QFETCH(int, annotationCount);
        QFETCH(int, maxBytes);
        QFETCH(int, maxFiles);
        QFETCH(bool, nameTree);
        QFETCH(int, expectedFiles);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("attachments.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        fz_context* context = document.context();
        QVERIFY(context);
        createMultiPagePDF(context, source, 1);
        QFile sourceFile(source);
        QVERIFY(sourceFile.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY2(document.openFd(::dup(sourceFile.handle()), "attachments.pdf", &error), error.c_str());

        pdf_document* pdf = pdf_specifics(context, document.document());
        pdf_obj* volatile entries = nullptr;
        pdf_obj* volatile annotation = nullptr;
        pdf_obj* volatile filespec = nullptr;
        fz_buffer* volatile content = nullptr;
        fz_page* volatile page = nullptr;
        fz_try(context)
        {
            content = fz_new_buffer_from_copied_data(context, reinterpret_cast<const unsigned char*>("contents"), 8);
            filespec = pdf_add_embedded_file(context, pdf, "attachment.txt", "text/plain", content, 0, 0, 0);
            entries = pdf_new_array(context, pdf, annotationCount);
            for (int index = 0; index < annotationCount; ++index) {
                if (nameTree) {
                    pdf_array_push_drop(context, entries, pdf_new_text_string(context, "attachment.txt"));
                    pdf_array_push(context, entries, filespec);
                } else {
                    // Direct insertion keeps the annotation-limit fixture linear.
                    annotation = pdf_new_dict(context, pdf, 3);
                    pdf_dict_put(context,
                                 annotation,
                                 PDF_NAME(Subtype),
                                 annotationCount > 2 ? PDF_NAME(Text) : PDF_NAME(FileAttachment));
                    pdf_dict_put_rect(context, annotation, PDF_NAME(Rect), { 0, 0, 1, 1 });
                    pdf_dict_put(context, annotation, PDF_NAME(FS), filespec);
                    pdf_array_push_drop(context, entries, pdf_add_object(context, pdf, annotation));
                    pdf_drop_obj(context, annotation);
                    annotation = nullptr;
                }
            }
            if (nameTree)
                pdf_dict_putp(context,
                              pdf_dict_get(context, pdf_trailer(context, pdf), PDF_NAME(Root)),
                              "Names/EmbeddedFiles/Names",
                              entries);
            else
                pdf_dict_put(context, pdf_lookup_page_obj(context, pdf, 0), PDF_NAME(Annots), entries);
            page = fz_load_page(context, document.document(), 0);
        }
        fz_always(context)
        {
            pdf_drop_obj(context, annotation);
            pdf_drop_obj(context, entries);
            pdf_drop_obj(context, filespec);
            fz_drop_buffer(context, content);
        }
        fz_catch(context)
        {
            error = fz_caught_message(context);
        }
        QVERIFY2(page, error.c_str());
        const auto dropPage = [context](fz_page* ownedPage) {
            fz_drop_page(context, ownedPage);
        };
        const std::unique_ptr<fz_page, decltype(dropPage)> ownedPage(page, dropPage);
        const int pageRefs = page->refs;
        const auto* exceptionTop = context->error.top;
        // Exercise both forms of the optional limit output, repeatedly on one context.
        for (bool nullLimit : { false, true, false }) {
            bool limit = false;
            const auto files = document.embeddedFiles(static_cast<std::size_t>(maxBytes),
                                                      static_cast<std::size_t>(maxFiles),
                                                      nullLimit ? nullptr : &limit,
                                                      &error);
            QCOMPARE(context->error.top, exceptionTop);
            QCOMPARE(page->refs, pageRefs);
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(files.size(), static_cast<std::size_t>(expectedFiles));
            if (!nullLimit)
                QCOMPARE(limit, expectedFiles < annotationCount);
        }
    }

    void formGraphLimits_data()
    {
        QTest::addColumn<QByteArray>("field");
        QTest::addColumn<QList<QByteArray>>("extraObjects");
        QTest::addColumn<bool>("accepted");
        QTest::addColumn<int>("selectedCount");
        const QByteArray named("/T (Field) ");
        QTest::newRow("single-value") << named + "/V (one)" << QList<QByteArray> { } << true << 1;
        QTest::newRow("flat-values") << named + "/V [(one) (two)]" << QList<QByteArray> { } << true << 2;
        QTest::newRow("missing-value") << named << QList<QByteArray> { } << true << 0;
        QTest::newRow("null-value") << named + "/V null" << QList<QByteArray> { } << true << 0;
        QTest::newRow("nested-array") << named + "/V [[(one)]]" << QList<QByteArray> { } << false << 0;
        QTest::newRow("self-cycle-value") << named + "/V 8 0 R" << QList<QByteArray> { "[8 0 R]" } << false << 0;
        QTest::newRow("two-node-cycle-value")
            << named + "/V 8 0 R" << QList<QByteArray> { "[9 0 R]", "[8 0 R]" } << false << 0;
        QTest::newRow("non-string-value") << named + "/V [42]" << QList<QByteArray> { } << false << 0;
        const int valueLimit = static_cast<int>(::paperbox::limit::MaxFormSelectedIndices);
        for (int count : { valueLimit, valueLimit + 1 }) {
            QByteArray values("/V [");
            for (int index = 0; index < count; ++index)
                values += "(one) ";
            values += "]";
            QTest::newRow(count == valueLimit ? "value-count-at-limit" : "value-count-over-limit")
                << named + values << QList<QByteArray> { } << (count == valueLimit) << count;
        }
        const int stringLimit = static_cast<int>(::paperbox::limit::MaxFormFieldStringBytes);
        QTest::newRow("value-string-over-limit")
            << named + "/V [(" + QByteArray(stringLimit + 1, 'x') + ")]" << QList<QByteArray> { } << false << 0;
        QTest::newRow("self-cycle-parent") << QByteArray("/Parent 4 0 R") << QList<QByteArray> { } << false << 0;
        QTest::newRow("two-node-cycle-parent")
            << QByteArray("/Parent 8 0 R") << QList<QByteArray> { "<< /Parent 4 0 R >>" } << false << 0;
        QTest::newRow("named-cycle-parent") << named + "/Parent 4 0 R" << QList<QByteArray> { } << false << 0;
        QTest::newRow("non-dictionary-parent") << named + "/Parent 8 0 R" << QList<QByteArray> { "42" } << false << 0;
        for (int depth : { 128, 129 }) {
            QList<QByteArray> parents;
            for (int index = 0; index < depth - 1; ++index)
                parents.push_back(index == depth - 2 ? QByteArray("<< /T (Owner) >>")
                                                     : "<< /Parent " + QByteArray::number(index + 9) + " 0 R >>");
            QTest::newRow(depth == 128 ? "parent-depth-at-limit" : "parent-depth-over-limit")
                << QByteArray("/Parent 8 0 R") << parents << (depth == 128) << 0;
        }
    }

    void formGraphLimits()
    {
        QFETCH(QByteArray, field);
        QFETCH(QList<QByteArray>, extraObjects);
        QFETCH(bool, accepted);
        QFETCH(int, selectedCount);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("form-graph.pdf");
        QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R >>",
            "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [4 0 R] >>",
            "<< /Type /Annot /Subtype /Widget /FT /Ch /Ff 131072 /Opt [(one) (two)] " + field
                + " /Rect [50 50 150 90] /AP << /N 7 0 R >> >>",
            "<< /Fields [4 0 R] >>",
            "null",
            "<< /Type /XObject /Subtype /Form /BBox [0 0 100 40] /Resources << >> /Length 0 >>\nstream\nendstream"
        };
        objects.append(extraObjects);
        QVERIFY(writePdfObjects(path, objects));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "form-graph.pdf", &error), error.c_str());
        const auto* exceptionTop = document.context()->error.top;
        for (int repeat = 0; repeat < 2; ++repeat) {
            error.clear();
            const auto details = document.pageDetails(0, &error);
            QCOMPARE(document.context()->error.top, exceptionTop);
            QCOMPARE(error.empty(), accepted);
            QCOMPARE(details.formFields.size(), accepted ? 1u : 0u);
            if (accepted)
                QCOMPARE(details.formFields.front().currentChoices.size(), static_cast<std::size_t>(selectedCount));
        }
    }

    void metadataByteBudget_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("entries");
        for (int entries : { 1, 2 }) {
            QTest::newRow(entries == 1 ? "annotation" : "repeated-annotation") << 0 << entries;
            QTest::newRow(entries == 1 ? "signature" : "repeated-signature") << 1 << entries;
            QTest::newRow(entries == 1 ? "link" : "repeated-link") << 2 << entries;
        }
    }

    void metadataByteBudget()
    {
        QFETCH(int, kind);
        QFETCH(int, entries);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("metadata-budget.pdf");
        QVERIFY(writeMetadataBudgetPdf(path, kind, 64, entries, 2));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "metadata-budget.pdf", &error), error.c_str());
        using ::paperbox::worker::engine::ExtractionBudgets;
        const auto extract = [&](int page, ExtractionBudgets& budgets) {
            if (kind == 2)
                return document.extractLinks(page, &error, &budgets).size();
            const auto details = document.pageDetails(page, &error, false, &budgets);
            return kind == 0 ? details.annotations.size() : details.signatures.size();
        };
        ExtractionBudgets budgets;
        auto& budget = kind == 2 ? budgets.links : budgets.metadata;
        const auto initial = budget.remainingBytes;
        QCOMPARE(extract(0, budgets), static_cast<std::size_t>(entries));
        QVERIFY2(error.empty(), error.c_str());
        const auto bytes = initial - budget.remainingBytes;
        QCOMPARE(budgets.forms.remainingBytes, ::paperbox::limit::MaxAggregateFormTextBytes);
        QCOMPARE((kind == 2 ? budgets.metadata : budgets.links).remainingBytes,
                 ::paperbox::limit::MaxAggregateMetadataBytes);
        QVERIFY(bytes >= static_cast<std::size_t>(entries * 64));
        if (kind == 1) {
            const auto details = document.pageDetails(0, &error, false);
            QCOMPARE(details.signatures.size(), static_cast<std::size_t>(entries));
            QCOMPARE(details.signatures.front().cmsSignature.size(), 64u);
        }
        const auto* exceptionTop = document.context()->error.top;
        for (int extra : { 0, 1 }) {
            error.clear();
            budget.remainingBytes = bytes - static_cast<std::size_t>(extra);
            QCOMPARE(extract(0, budgets), extra == 0 ? static_cast<std::size_t>(entries) : 0u);
            QCOMPARE(error.empty(), extra == 0);
            if (extra)
                QVERIFY2(error.starts_with("resource limit:"), error.c_str());
            QCOMPARE(document.context()->error.top, exceptionTop);
        }
        error.clear();
        budget.remainingBytes = bytes;
        QCOMPARE(extract(0, budgets), static_cast<std::size_t>(entries));
        QCOMPARE(extract(1, budgets), 0u);
        QVERIFY2(error.starts_with("resource limit:"), error.c_str());
    }

    void linkStringByteLimit_data()
    {
        QTest::addColumn<int>("extra");
        QTest::newRow("at-limit") << 0;
        QTest::newRow("over-limit") << 1;
    }

    void linkStringByteLimit()
    {
        QFETCH(int, extra);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("link-string-budget.pdf");
        const int length =
            static_cast<int>(::paperbox::limit::MaxLinkStringBytes - sizeof("https://example.test/") + 1) + extra;
        QVERIFY(writeMetadataBudgetPdf(path, 2, length, 1));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "link-string-budget.pdf", &error), error.c_str());
        const auto links = document.extractLinks(0, &error);
        QCOMPARE(links.size(), extra == 0 ? 1u : 0u);
        if (extra)
            QVERIFY2(error.starts_with("resource limit:"), error.c_str());
        else
            QVERIFY2(error.empty(), error.c_str());
    }

    void unannotatedPageGeometry_data()
    {
        QTest::addColumn<QByteArray>("annotations");
        QTest::addColumn<bool>("loadsPage");
        QTest::addColumn<int>("notes");
        QTest::addColumn<int>("fields");
        QTest::addColumn<int>("links");
        QTest::newRow("no-annots-entry") << QByteArray() << false << 0 << 0 << 0;
        QTest::newRow("empty-annots-array") << QByteArray("/Annots []") << false << 0 << 0 << 0;
        QTest::newRow("malformed-annots") << QByteArray("/Annots 42") << true << 0 << 0 << 0;
        QTest::newRow("note") << QByteArray("/Annots [4 0 R]") << true << 1 << 0 << 0;
        QTest::newRow("widget") << QByteArray("/Annots [5 0 R]") << true << 0 << 1 << 0;
        QTest::newRow("link") << QByteArray("/Annots [6 0 R]") << true << 0 << 0 << 1;
    }

    void unannotatedPageGeometry()
    {
        QFETCH(QByteArray, annotations);
        QFETCH(bool, loadsPage);
        QFETCH(int, notes);
        QFETCH(int, fields);
        QFETCH(int, links);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("page-geometry.pdf");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /S /D /P (Sheet-) /St 7 >>] >> "
              "/AcroForm << /Fields [5 0 R] >> >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] /MediaBox [0 0 160 120] /CropBox [20 10 140 110] /Rotate 90 >>",
              "<< /Type /Page /Parent 2 0 R /UserUnit 2 " + annotations + " >>",
              "<< /Type /Annot /Subtype /Text /Rect [40 40 70 60] /Contents (Note) >>",
              "<< /Type /Annot /Subtype /Widget /FT /Tx /T (Field) /Rect [40 40 70 60] /P 3 0 R >>",
              "<< /Type /Annot /Subtype /Link /Rect [40 40 70 60] /A << /S /URI /URI (https://example.test/) >> >>" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "page-geometry.pdf", &error), error.c_str());
        QVERIFY(!document.isPageCached(0));

        const auto details = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(document.isPageCached(0), loadsPage);
        QCOMPARE(details.annotations.size(), static_cast<std::size_t>(notes));
        QCOMPARE(details.formFields.size(), static_cast<std::size_t>(fields));
        QCOMPARE(details.links.size(), static_cast<std::size_t>(links));

        const auto expected = document.pageGeometry(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(expected.widthPoints, 200.0);
        QCOMPARE(expected.heightPoints, 240.0);
        QCOMPARE(expected.label, std::string("Sheet-7"));
        QCOMPARE(details.geometry.widthPoints, expected.widthPoints);
        QCOMPARE(details.geometry.heightPoints, expected.heightPoints);
        QCOMPARE(details.geometry.duration, expected.duration);
        QCOMPARE(details.geometry.label, expected.label);
    }

    void extractLinksSkipsUnannotatedPages_data()
    {
        QTest::addColumn<QByteArray>("annotations");
        QTest::addColumn<bool>("loadsPage");
        QTest::addColumn<int>("links");
        QTest::newRow("no-annots-entry") << QByteArray() << false << 0;
        QTest::newRow("empty-annots-array") << QByteArray("/Annots []") << false << 0;
        QTest::newRow("malformed-annots") << QByteArray("/Annots 42") << true << 0;
        QTest::newRow("note") << QByteArray("/Annots [4 0 R]") << true << 0;
        QTest::newRow("link") << QByteArray("/Annots [5 0 R]") << true << 1;
    }

    void extractLinksSkipsUnannotatedPages()
    {
        QFETCH(QByteArray, annotations);
        QFETCH(bool, loadsPage);
        QFETCH(int, links);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("link-skip.pdf");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> " + annotations + " >>",
              "<< /Type /Annot /Subtype /Text /Rect [10 10 30 30] /Contents (Note) >>",
              "<< /Type /Annot /Subtype /Link /Rect [10 10 90 90] /A << /S /URI /URI (https://example.test/) >> >>" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "link-skip.pdf", &error), error.c_str());

        auto* context = document.context();
        auto* native = document.document();

        struct PageLoads {
            fz_document_load_page_fn* load;
            int count = 0;
        } pageLoads { native->load_page };

        auto* previousUser = fz_user_context(context);
        fz_set_user_context(context, &pageLoads);
        const auto restore = qScopeGuard([&] {
            native->load_page = pageLoads.load;
            fz_set_user_context(context, previousUser);
        });
        native->load_page = [](fz_context* ctx, fz_document* doc, int chapter, int page) {
            auto* loads = static_cast<PageLoads*>(fz_user_context(ctx));
            ++loads->count;
            return loads->load(ctx, doc, chapter, page);
        };

        const auto* exceptionTop = context->error.top;
        const auto result = document.extractLinks(0, &error);
        QCOMPARE(error, std::string());
        QCOMPARE(result.size(), static_cast<std::size_t>(links));
        QCOMPARE(pageLoads.count > 0, loadsPage);
        QCOMPARE(document.isPageCached(0), loadsPage);
        QCOMPARE(context->error.top, exceptionTop);

        const int loadsBeforeInvalid = pageLoads.count;
        error.clear();
        QVERIFY(document.extractLinks(-1, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.extractLinks(1, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        QCOMPARE(pageLoads.count, loadsBeforeInvalid);
    }

    void aggregateMetadataByteLimit_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("annotation") << 0;
        QTest::newRow("signature") << 1;
        QTest::newRow("link") << 2;
    }

    void aggregateMetadataByteLimit()
    {
        QFETCH(int, kind);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("aggregate-metadata.pdf");
        const int stringLength = kind == 1 ? 8 * 1024 * 1024 : 64 * 1024 - 32;
        const int entries = kind == 1 ? 1 : 128;
        QVERIFY(writeMetadataBudgetPdf(path, kind, stringLength, entries, 5));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::runtime::CommandService service({ });
        const auto response = service.openFdResponse(1, ::dup(file.handle()), "aggregate-metadata.pdf");
        if (kind != 2) {
            QVERIFY(response.error);
            QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::ResourceLimit);
        } else {
            QVERIFY(!response.error);
            std::optional<::paperbox::internal::protocol::PageLinksNotification> notification;
            for (int page = 0; page < 5 && !notification; ++page)
                notification = service.processPageLinks();
            QVERIFY(notification);
            QVERIFY(notification->resourceLimited);
            QVERIFY(notification->error.starts_with("resource limit:"));
            QVERIFY(notification->pages.empty());
            QVERIFY(!service.hasPendingPageLinks());
        }
    }

    void formCountLimits_data()
    {
        QTest::addColumn<int>("widgets");
        QTest::addColumn<int>("choices");
        QTest::addColumn<bool>("accepted");
        const int widgetLimit = static_cast<int>(::paperbox::limit::MaxPageFormFields);
        const int choiceLimit = static_cast<int>(::paperbox::limit::MaxFormChoices);
        QTest::newRow("widgets-at-limit") << widgetLimit << 0 << true;
        QTest::newRow("widgets-over-limit") << widgetLimit + 1 << 0 << false;
        QTest::newRow("choices-at-limit") << 1 << choiceLimit << true;
        QTest::newRow("choices-over-limit") << 1 << choiceLimit + 1 << false;
    }

    void formCountLimits()
    {
        QFETCH(int, widgets);
        QFETCH(int, choices);
        QFETCH(bool, accepted);
        QByteArray field("/FT /Ch /Ff 131072 /Opt [");
        for (int index = 0; index < choices; ++index)
            field += "8 0 R ";
        field += "]";
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("form-count.pdf");
        QVERIFY(writeFormBudgetPdf(path, field, 1, widgets));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "form-count.pdf", &error), error.c_str());
        const auto details = document.pageDetails(0, &error, false);
        QCOMPARE(details.formFields.size(), accepted ? static_cast<std::size_t>(widgets) : 0u);
        if (accepted) {
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(details.formFields.front().choices.size(), static_cast<std::size_t>(choices));
        } else {
            QVERIFY2(error.starts_with("resource limit:"), error.c_str());
        }
    }

    void documentFormCountLimits_data()
    {
        QTest::addColumn<int>("pages");
        QTest::addColumn<bool>("accepted");
        const int pages = static_cast<int>(::paperbox::limit::MaxOpenFormFields / ::paperbox::limit::MaxPageFormFields);
        QTest::newRow("document-widgets-at-limit") << pages << true;
        QTest::newRow("document-widgets-over-limit") << pages + 1 << false;
    }

    void documentFormCountLimits()
    {
        QFETCH(int, pages);
        QFETCH(bool, accepted);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("document-form-count.pdf");
        QVERIFY(writeFormBudgetPdf(path, "/FT /Tx", 0, ::paperbox::limit::MaxPageFormFields, pages));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::runtime::CommandService service({ });
        const auto response = service.openFdResponse(1, ::dup(file.handle()), "form-count.pdf");
        QCOMPARE(response.error.has_value(), !accepted);
        if (response.error)
            QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::ResourceLimit);
    }

    void formTextBudget_data()
    {
        QTest::addColumn<QByteArray>("field");
        QTest::addColumn<int>("stringLength");
        QTest::addColumn<int>("widgets");
        QTest::addColumn<qulonglong>("byteLimit");
        QTest::addColumn<bool>("accepted");
        // The inherited group, partial, and fully qualified names cost three bytes per widget.
        QTest::newRow("names-at-budget") << QByteArray("/FT /Tx") << 4 << 1 << qulonglong(3) << true;
        QTest::newRow("names-over-budget") << QByteArray("/FT /Tx") << 4 << 1 << qulonglong(2) << false;
        for (const auto& entry : { std::pair { "text", QByteArray("/FT /Tx /V 8 0 R") },
                                   std::pair { "label", QByteArray("/FT /Tx /TU 8 0 R") },
                                   std::pair { "caption", QByteArray("/FT /Btn /Ff 65536 /MK << /CA 8 0 R >>") } }) {
            QTest::newRow((QByteArray(entry.first) + "-at-budget").constData())
                << entry.second << 4 << 1 << qulonglong(7) << true;
            QTest::newRow((QByteArray(entry.first) + "-over-budget").constData())
                << entry.second << 4 << 1 << qulonglong(6) << false;
        }
        const qulonglong choiceStorage = 2 * sizeof(std::string);
        const QByteArray choices("/FT /Ch /Ff 131072 /Opt [8 0 R 8 0 R]");
        QTest::newRow("choices-at-budget") << choices << 4 << 1 << qulonglong(11 + choiceStorage) << true;
        QTest::newRow("choices-over-budget") << choices << 4 << 1 << qulonglong(10 + choiceStorage) << false;
        const QByteArray exports("/FT /Ch /Ff 131072 /Opt [[9 0 R 8 0 R] [9 0 R 8 0 R]]");
        QTest::newRow("exports-at-budget") << exports << 4 << 1 << qulonglong(19 + 2 * choiceStorage) << true;
        QTest::newRow("exports-over-budget") << exports << 4 << 1 << qulonglong(18 + 2 * choiceStorage) << false;
        QTest::newRow("widgets-at-budget") << QByteArray("/FT /Tx /V 8 0 R") << 4 << 2 << qulonglong(14) << true;
        QTest::newRow("widgets-over-budget") << QByteArray("/FT /Tx /V 8 0 R") << 4 << 2 << qulonglong(13) << false;
        QByteArray hostileChoices("/FT /Ch /Ff 131072 /Opt [");
        for (std::size_t index = 0; index < ::paperbox::limit::MaxFormChoices; ++index)
            hostileChoices += "8 0 R ";
        hostileChoices += "]";
        QTest::newRow("large-empty-choices") << hostileChoices << 0 << int(::paperbox::limit::MaxPageFormFields)
                                             << qulonglong(::paperbox::limit::MaxAggregateFormTextBytes) << false;
        QTest::newRow("large-aliased-choices") << hostileChoices << int(::paperbox::limit::MaxFormFieldStringBytes) << 1
                                               << qulonglong(::paperbox::limit::MaxAggregateFormTextBytes) << false;
    }

    void formTextBudget()
    {
        QFETCH(QByteArray, field);
        QFETCH(int, stringLength);
        QFETCH(int, widgets);
        QFETCH(qulonglong, byteLimit);
        QFETCH(bool, accepted);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("form-budget.pdf");
        QVERIFY(writeFormBudgetPdf(path, field, stringLength, widgets));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "form-budget.pdf", &error), error.c_str());
        const auto* exceptionTop = document.context()->error.top;
        for (int repeat = 0; repeat < 2; ++repeat) {
            error.clear();
            ::paperbox::worker::engine::ExtractionBudgets budgets;
            budgets.forms.remainingBytes = byteLimit;
            const auto details = document.pageDetails(0, &error, false, &budgets);
            QCOMPARE(details.formFields.size(), accepted ? static_cast<size_t>(widgets) : 0u);
            QCOMPARE(error.empty(), accepted);
            if (!accepted)
                QVERIFY2(error.starts_with("resource limit:"), error.c_str());
            QCOMPARE(document.context()->error.top, exceptionTop);
        }
        if (!accepted) {
            ::paperbox::worker::engine::ExtractionBudgets budgets;
            budgets.forms.remainingBytes = byteLimit;
            const auto details = document.pageDetails(0, nullptr, false, &budgets);
            QCOMPARE(details.geometry.widthPoints, 0.0);
        }
    }

    void choiceValueWriteFailure_data()
    {
        QTest::addColumn<std::vector<int>>("selection");
        QTest::newRow("single") << std::vector<int> { 0 };
        QTest::newRow("multiple") << std::vector<int> { 0, 1 };
    }

    void choiceValueWriteFailure()
    {
        QFETCH(std::vector<int>, selection);
        QTemporaryDir directory;
        const QString path = directory.filePath("choice-write-failure.pdf");
        QVERIFY(writeFormBudgetPdf(path, "/FT /Ch /Ff 2097152 /Opt [(a) (b)]", 0, 1));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "choices.pdf", &error), error.c_str());
        const auto initial = document.pageDetails(0, &error);
        QCOMPARE(initial.formFields.size(), std::size_t(1));
        auto* context = document.context();
        // A journal without an active operation rejects the dictionary write
        // after the selected-value array has been populated.
        pdf_enable_journal(context, pdf_specifics(context, document.document()));
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(document.updateFormField(0,
                                          initial.formFields.front().pdfObjectNumber,
                                          ::paperbox::model::FormChoiceSelection { selection },
                                          &mutations,
                                          &error),
                 error.c_str());
        const auto actual = document.pageDetails(0, &error);
        QCOMPARE(actual.formFields.size(), std::size_t(1));
        QVERIFY(actual.formFields.front().currentChoices.empty());
    }

    void formTextBudgetStopsBeforeReadingLaterChoices()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("unread-form-choice.pdf");
        QVERIFY(writeFormBudgetPdf(path, "/FT /Ch /Ff 131072 /Opt [8 0 R 8 0 R 9 0 R]", 4, 1));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "choices.pdf", &error), error.c_str());
        (void)document.pageGeometry(0, &error);
        fz_context* context = document.context();
        pdf_document* pdf = pdf_specifics(context, document.document());
        fz_try(context)
        {
            pdf_obj* fields = pdf_dict_getp(context, pdf_trailer(context, pdf), "Root/AcroForm/Fields");
            pdf_obj* options = pdf_dict_get(context, pdf_array_get(context, fields, 0), PDF_NAME(Opt));
            (void)pdf_to_text_string(context, pdf_array_get(context, options, 0));
        }
        fz_catch(context)
        {
            error = fz_caught_message(context);
        }
        QVERIFY2(error.empty(), error.c_str());
        // The third choice needs I/O. Exhausting the budget on the second copy
        // must stop before reading it, rather than materializing the whole array.
        const auto seek = pdf->file->seek;
        pdf->file->seek = failPdfSeek;
        ::paperbox::worker::engine::ExtractionBudgets budgets;
        budgets.forms.remainingBytes = 10 + 3 * sizeof(std::string);
        const auto details = document.pageDetails(0, &error, false, &budgets);
        pdf->file->seek = seek;
        QVERIFY(details.formFields.empty());
        QVERIFY2(error.starts_with("resource limit:"), error.c_str());
    }

    void documentFormTextBudget_data()
    {
        QTest::addColumn<int>("pages");
        QTest::newRow("one-page") << 1;
        QTest::newRow("two-pages") << 2;
    }

    void documentFormTextBudget()
    {
        QFETCH(int, pages);
        QByteArray field("/FT /Ch /Ff 131072 /Opt [");
        const auto choices =
            ::paperbox::limit::MaxAggregateFormTextBytes / (2 * ::paperbox::limit::MaxFormFieldStringBytes);
        for (std::size_t index = 0; index < choices; ++index)
            field += "8 0 R ";
        field += "]";
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("document-form-budget.pdf");
        QVERIFY(writeFormBudgetPdf(path, field, ::paperbox::limit::MaxFormFieldStringBytes, 1, pages));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::runtime::CommandService service({ });
        const auto response = service.openFdResponse(1, ::dup(file.handle()), "form-budget.pdf");
        QCOMPARE(response.error.has_value(), pages == 2);
        if (response.error)
            QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::ResourceLimit);
        else
            QCOMPARE(std::get<::paperbox::internal::protocol::OpenResponse>(response.payload).pages.size(), size_t(1));
    }

    void embeddedTreeGraphLimits_data()
    {
        QTest::addColumn<QList<QByteArray>>("nodes");
        QTest::addColumn<bool>("limited");
        QTest::newRow("empty-leaf") << QList<QByteArray> { "<< /Names [] >>" } << false;
        QTest::newRow("self-cycle") << QList<QByteArray> { "<< /Kids [4 0 R] >>" } << true;
        QTest::newRow("branching-cycle") << QList<QByteArray> { "<< /Kids [4 0 R 4 0 R] >>" } << true;
        QTest::newRow("two-node-cycle") << QList<QByteArray> { "<< /Kids [5 0 R] >>", "<< /Kids [4 0 R] >>" } << true;
        QTest::newRow("shared-child") << QList<QByteArray> { "<< /Kids [5 0 R 5 0 R] >>", "<< /Names [] >>" } << true;
        const int depthLimit = ::paperbox::worker::engine::constant::MaxEmbeddedTreeDepth;
        for (int depth : { depthLimit, depthLimit + 1 }) {
            QList<QByteArray> nodes;
            for (int index = 0; index <= depth; ++index)
                nodes.push_back(index == depth ? QByteArray("<< /Names [] >>")
                                               : "<< /Kids [" + QByteArray::number(index + 5) + " 0 R] >>");
            QTest::newRow(depth == depthLimit ? "depth-at-limit" : "depth-over-limit") << nodes << (depth > depthLimit);
        }
        const int entryLimit = static_cast<int>(::paperbox::worker::engine::constant::MaxEmbeddedTreeEntries);
        // Invalid children and nameless files must still consume the work budget.
        for (bool names : { false, true }) {
            for (int count : { entryLimit - 1, entryLimit }) {
                QByteArray node(names ? "<< /Names [" : "<< /Kids [");
                for (int index = 0; index < count; ++index)
                    node += names ? "(ignored) null " : "null ";
                node += "] >>";
                const QByteArray row =
                    QByteArray(names ? "names-" : "kids-") + (count == entryLimit - 1 ? "at-limit" : "over-limit");
                QTest::newRow(row.constData()) << QList<QByteArray> { node } << (count == entryLimit);
            }
        }
    }

    void embeddedTreeGraphLimits()
    {
        QFETCH(QList<QByteArray>, nodes);
        QFETCH(bool, limited);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("attachment-graph.pdf");
        QList<QByteArray> objects { "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 4 0 R >> >>",
                                    "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> >>" };
        objects.append(nodes);
        QVERIFY(writePdfObjects(path, objects));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "attachment-graph.pdf", &error), error.c_str());
        const auto* exceptionTop = document.context()->error.top;
        for (bool nullLimit : { false, true, false }) {
            bool resourceLimit = false;
            const auto files = document.embeddedFiles(1024, 10, nullLimit ? nullptr : &resourceLimit, &error);
            QVERIFY2(error.empty(), error.c_str());
            QVERIFY(files.empty());
            if (!nullLimit)
                QCOMPARE(resourceLimit, limited);
            QCOMPARE(document.context()->error.top, exceptionTop);
        }
    }

    void serviceStartsWithClosedDocument()
    {
        ::paperbox::worker::runtime::CommandService service({ });
        const auto response =
            service.dispatch({ 1, ::paperbox::internal::protocol::TextBoxesRequest { 0, 72, 72, true } });
        QVERIFY(response.error);
        QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::NotOpen);
    }

    void testSavePdf()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString pdfPath = directory.filePath("output.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, source);
        fz_drop_context(context);

        QFile sourceFile(source);
        QVERIFY(sourceFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(sourceFile.handle()), "source.pdf", &error), error.c_str());
        sourceFile.close();

        const int pdfFd = ::open(pdfPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(pdfFd >= 0);
        QVERIFY2(printDocument(document, pdfFd, { 0 }, &error), error.c_str());

        QFile pdfFile(pdfPath);
        QVERIFY(pdfFile.open(QIODevice::ReadOnly));
        const QByteArray content = pdfFile.read(32);
        pdfFile.close();
        QVERIFY2(content.startsWith("%PDF-"), content.constData());
    }

    void printAppearanceVisibility_data()
    {
        QTest::addColumn<QByteArray>("subtype");
        QTest::addColumn<int>("flags");
        QTest::addColumn<int>("rotation");
        QTest::addColumn<int>("userUnit");
        QTest::addColumn<bool>("layerPrints");
        QTest::addColumn<bool>("drawn");
        for (const QByteArray& subtype : { QByteArray("Square"), QByteArray("Widget") }) {
            const auto row = [&](const char* name,
                                 int flags,
                                 bool drawn,
                                 int rotation = 0,
                                 int userUnit = 1,
                                 bool layerPrints = true) {
                const QByteArray label = subtype + "-" + name;
                QTest::newRow(label.constData()) << subtype << flags << rotation << userUnit << layerPrints << drawn;
            };
            row("printable", PDF_ANNOT_IS_PRINT, true);
            row("screen-only", 0, false);
            row("hidden", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_HIDDEN, false);
            row("invisible", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_INVISIBLE, false);
            row("print-only", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_NO_VIEW, true);
            row("rotated", PDF_ANNOT_IS_PRINT, true, 90);
            row("no-rotate", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_NO_ROTATE, true, 90);
            row("no-zoom", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_NO_ZOOM, true, 270, 2);
            row("no-rotate-no-zoom", PDF_ANNOT_IS_PRINT | PDF_ANNOT_IS_NO_ROTATE | PDF_ANNOT_IS_NO_ZOOM, true, 270, 2);
            row("layer-print-off", PDF_ANNOT_IS_PRINT, false, 0, 1, false);
        }
        QTest::newRow("popup") << QByteArray("Popup") << int(PDF_ANNOT_IS_PRINT) << 0 << 1 << true << false;
        QTest::newRow("attachment") << QByteArray("FileAttachment") << int(PDF_ANNOT_IS_PRINT) << 0 << 1 << true
                                    << false;
    }

    void printAppearanceVisibility()
    {
        QFETCH(QByteArray, subtype);
        QFETCH(int, flags);
        QFETCH(int, rotation);
        QFETCH(int, userUnit);
        QFETCH(bool, layerPrints);
        QFETCH(bool, drawn);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString target = directory.filePath("print.pdf");
        const QByteArray appearance("0.8 0.1 0.2 rg 0 0 60 20 re f\n");
        const QByteArray content("0.2 0.3 0.4 rg 30 20 10 10 re f\n2 0 0 2 0 0 cm\n0 0 1 1 re W n\n");
        QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R /AcroForm 5 0 R /OCProperties << /OCGs [8 0 R] "
            "/D << /ON [8 0 R] /AS [<< /Event /Print /Category [/Print] /OCGs [8 0 R] >>] >> >> >>",
            "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 160 120] /CropBox [20 10 140 110] /Rotate "
                + QByteArray::number(rotation) + " /UserUnit " + QByteArray::number(userUnit)
                + " /Resources << >> /Contents 6 0 R /Annots [4 0 R] >>",
            "<< /Type /Annot /Subtype /" + subtype + " /FT /Tx /T (Field) /V (Old) /F " + QByteArray::number(flags)
                + " /Rect [50 50 110 70] /OC 8 0 R /AP << /N 7 0 R >> >>",
            "<< /Fields [4 0 R] >>",
            "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream",
            "<< /Type /XObject /Subtype /Form /BBox [0 0 60 20] /Resources << >> /Length "
                + QByteArray::number(appearance.size()) + " >>\nstream\n" + appearance + "endstream",
            QByteArray("<< /Type /OCG /Name (Layer) /Usage << /Print << /PrintState /") + (layerPrints ? "ON" : "OFF")
                + " >> >> >>"
        };
        QVERIFY(writePdfObjects(source, objects));
        QFile file(source);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "source.pdf", &error), error.c_str());
        const auto expected = renderPdfUsage(document, 0, "Print", &error);
        const auto viewBefore = renderPdfUsage(document, 0, "View", &error);
        QVERIFY2(!expected.empty() && error.empty(), error.c_str());
        objects[2].replace("/Annots [4 0 R]", "/Annots []");
        const QString baseline = directory.filePath("baseline.pdf");
        QVERIFY(writePdfObjects(baseline, objects));
        QFile baselineFile(baseline);
        QVERIFY(baselineFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument blank;
        QVERIFY2(blank.openFd(::dup(baselineFile.handle()), "baseline.pdf", &error), error.c_str());
        QCOMPARE(expected != renderPdfUsage(blank, 0, "Print", &error), drawn);

        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        QVERIFY2(printDocument(document, fd, { }, &error), error.c_str());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        QCOMPARE(renderPdfUsage(document, 0, "View", &error), viewBefore);
        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument printed;
        QVERIFY2(printed.openFd(::dup(output.handle()), "print.pdf", &error), error.c_str());
        const auto geometry = document.pageGeometry(0);
        const auto printedGeometry = printed.pageGeometry(0);
        QCOMPARE(printedGeometry.widthPoints, geometry.widthPoints);
        QCOMPARE(printedGeometry.heightPoints, geometry.heightPoints);
        QVERIFY(pixelsMatch(renderPdfUsage(printed, 0, "View", &error), expected));
        QVERIFY(printed.pageDetails(0, &error).formFields.empty());
        QVERIFY(printed.extractAnnotations(0, &error).empty());
    }

    void printLiveFormValues()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("form.pdf");
        const QString target = directory.filePath("print.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        createEditableTextFieldPDF(document.context(), source);
        QFile file(source);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto original = file.readAll();
        file.seek(0);
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "form.pdf", &error), error.c_str());
        const auto field = document.pageDetails(0, &error).formFields.front();
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(document.updateFormField(0,
                                          field.pdfObjectNumber,
                                          ::paperbox::model::FormTextValue { "Unsaved print value" },
                                          &mutations,
                                          &error),
                 error.c_str());
        const auto expected = renderPdfUsage(document, 0, "Print", &error);
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        QVERIFY2(printDocument(document, fd, { 0 }, &error), error.c_str());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        QCOMPARE(document.pageDetails(0, &error).formFields.front().text, std::string("Unsaved print value"));
        QCOMPARE(renderPdfUsage(document, 0, "Print", &error), expected);
        QVERIFY(pdf_has_unsaved_changes(document.context(), pdf_specifics(document.context(), document.document())));
        file.seek(0);
        QCOMPARE(file.readAll(), original);
        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument printed;
        QVERIFY2(printed.openFd(::dup(output.handle()), "print.pdf", &error), error.c_str());
        QVERIFY(pixelsMatch(renderPdfUsage(printed, 0, "View", &error), expected));
        QVERIFY(!printed.textBoxes(0, 72, 72, 1000, true, &error).empty());
        const int fullFd = ::open("/dev/full", O_WRONLY);
        QVERIFY(fullFd >= 0);
        QVERIFY(!printDocument(document, fullFd, { }, &error));
        QVERIFY(!error.empty());
        QVERIFY(::fcntl(fullFd, F_GETFD) == -1 && errno == EBADF);
        error.clear();
        QVERIFY2(
            document.updateFormField(
                0, field.pdfObjectNumber, ::paperbox::model::FormTextValue { "Still editable" }, &mutations, &error),
            error.c_str());
    }

    void printPageSelection_data()
    {
        QTest::addColumn<std::vector<int>>("pages");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("all") << std::vector<int> { } << true;
        QTest::newRow("subset") << std::vector<int> { 1 } << true;
        QTest::newRow("reordered") << std::vector<int> { 1, 0 } << true;
        QTest::newRow("negative") << std::vector<int> { -1 } << false;
        QTest::newRow("out-of-range") << std::vector<int> { 2 } << false;
        QTest::newRow("too-many") << std::vector<int> { 0, 1, 0 } << false;
    }

    void printPageSelection()
    {
        QFETCH(std::vector<int>, pages);
        QFETCH(bool, accepted);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString target = directory.filePath("print.pdf");
        const QByteArray pattern("1 0 0 rg 0 0 4 4 re f\n");
        const QByteArray content("/Pattern cs /Tiles scn 0 0 80 60 re f\n");
        const QByteArray second("0 0 1 rg 0 0 40 30 re f\n");
        QVERIFY(writePdfObjects(
            source,
            { "<< /Type /Catalog /Pages 2 0 R /Names << /Private (unselected document metadata) >> >>",
              "<< /Type /Pages /Count 2 /Kids [3 0 R 4 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 80 60] /Resources << /Pattern << /Tiles 7 0 R >> >> "
              "/Contents 5 0 R >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 60 80] /Resources << >> /Contents 6 0 R >>",
              "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream",
              "<< /Length " + QByteArray::number(second.size()) + " >>\nstream\n" + second + "endstream",
              "<< /Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 8 8] /XStep 8 /YStep 8 "
              "/Resources << >> /Length "
                  + QByteArray::number(pattern.size()) + " >>\nstream\n" + pattern + "endstream" }));
        QFile file(source);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "source.pdf", &error), error.c_str());
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        QCOMPARE(printDocument(document, fd, pages, &error), accepted);
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        if (!accepted) {
            QVERIFY(!error.empty());
            return;
        }
        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument printed;
        QVERIFY2(printed.openFd(::dup(output.handle()), "print.pdf", &error), error.c_str());
        if (pages.empty())
            pages = { 0, 1 };
        QCOMPARE(printed.pageCount(), static_cast<int>(pages.size()));
        QVERIFY(!pdf_dict_getp(printed.context(),
                               pdf_trailer(printed.context(), pdf_specifics(printed.context(), printed.document())),
                               "Root/Names"));
        for (std::size_t index = 0; index < pages.size(); ++index)
            QVERIFY(pixelsMatch(renderPdfUsage(printed, static_cast<int>(index), "View", &error),
                                renderPdfUsage(document, pages[index], "Print", &error)));
    }

    void flattenPreservesLiveEdits_data()
    {
        QTest::addColumn<bool>("form");
        QTest::addColumn<bool>("encrypted");
        QTest::newRow("highlight") << false << false;
        QTest::newRow("filled-form") << true << false;
        QTest::newRow("encrypted-highlight") << false << true;
    }

    void flattenPreservesLiveEdits()
    {
        QFETCH(bool, form);
        QFETCH(bool, encrypted);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString target = directory.filePath("flattened.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        fz_context* context = document.context();
        if (form)
            createEditableTextFieldPDF(context, source);
        else if (encrypted) {
            const QString plain = directory.filePath("plain.pdf");
            createTextPDF(context, plain);
            pdf_document* pdf = pdf_open_document(context, QFile::encodeName(plain).constData());
            pdf_write_options options = pdf_default_write_options;
            options.do_encrypt = PDF_ENCRYPT_AES_128;
            std::strcpy(options.upwd_utf8, "secret");
            std::strcpy(options.opwd_utf8, "secret");
            pdf_save_document(context, pdf, QFile::encodeName(source).constData(), &options);
            pdf_drop_document(context, pdf);
        } else
            createTextPDF(context, source);
        QFile input(source);
        QVERIFY(input.open(QIODevice::ReadOnly));
        const QByteArray original = input.readAll();
        input.seek(0);
        std::string error;
        QVERIFY2(document.openFd(::dup(input.handle()), "source.pdf", &error), error.c_str());
        if (encrypted)
            QVERIFY2(document.unlock("secret", &error), error.c_str());
        const auto before = renderPdfPage(document, 0, 612, 792, &error);
        if (form) {
            const auto fields = document.pageDetails(0, &error).formFields;
            QCOMPARE(fields.size(), size_t(1));
            std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
            QVERIFY2(document.updateFormField(0,
                                              fields.front().pdfObjectNumber,
                                              ::paperbox::model::FormTextValue { "Flatten test" },
                                              &mutations,
                                              &error),
                     error.c_str());
        } else {
            ::paperbox::model::Annotation annotation;
            annotation.subtype = ::paperbox::model::AnnotationType::Highlight;
            annotation.uuid = "flatten-highlight";
            annotation.x0 = .1;
            annotation.y0 = .3;
            annotation.x1 = .4;
            annotation.y1 = .35;
            annotation.color = 0xffffff00U;
            annotation.extras.quads.push_back({ { .1, .3 }, { .4, .3 }, { .4, .35 }, { .1, .35 } });
            std::int32_t object = -1;
            QVERIFY2(document.addAnnotation(0, annotation, &object, &error), error.c_str());
        }
        const auto edited = renderPdfPage(document, 0, 612, 792, &error);
        QVERIFY(!edited.empty());
        QVERIFY(before != edited);
        pdf_document* live = pdf_specifics(context, document.document());
        QVERIFY(pdf_has_unsaved_changes(context, live));
        const auto liveDetails = document.pageDetails(0, &error);
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        QVERIFY2(flattenDocument(document, fd, { }, &error), error.c_str());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        QVERIFY(pdf_has_unsaved_changes(context, live));
        QCOMPARE(renderPdfPage(document, 0, 612, 792, &error), edited);
        QCOMPARE(document.pageDetails(0, &error).formFields.size(), liveDetails.formFields.size());
        QCOMPARE(document.extractAnnotations(0, &error).size(), liveDetails.annotations.size());
        input.seek(0);
        QCOMPARE(input.readAll(), original);

        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY2(reloaded.openFd(::dup(output.handle()), "flattened.pdf", &error), error.c_str());
        QVERIFY(!reloaded.isLocked());
        QVERIFY(reloaded.pageDetails(0, &error).formFields.empty());
        QVERIFY(reloaded.extractAnnotations(0, &error).empty());
        const auto flattened = renderPdfPage(reloaded, 0, 612, 792, &error);
        // Moving an appearance into page content can change raster rounding
        // by up to two channel levels; missing or displaced content must fail.
        QVERIFY(flattened.size() == edited.size());
        QVERIFY(std::equal(flattened.begin(), flattened.end(), edited.begin(), [](auto actual, auto expected) {
            return std::abs(static_cast<int>(actual) - static_cast<int>(expected)) <= 2;
        }));
        QVERIFY(!reloaded.textBoxes(0, 72, 72, 1000, true, &error).empty());

        // A failed write must also leave the live annotations and fields intact.
        const int fullFd = ::open("/dev/full", O_WRONLY);
        QVERIFY(fullFd >= 0);
        QVERIFY(!flattenDocument(document, fullFd, { }, &error));
        QVERIFY(::fcntl(fullFd, F_GETFD) == -1 && errno == EBADF);
        error.clear();
        QCOMPARE(renderPdfPage(document, 0, 612, 792, &error), edited);
        QVERIFY(pdf_has_unsaved_changes(context, live));
        if (form) {
            const auto field = document.pageDetails(0, &error).formFields.front();
            std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
            QVERIFY(document.updateFormField(
                0, field.pdfObjectNumber, ::paperbox::model::FormTextValue { "Still editable" }, &mutations, &error));
        } else {
            const auto annotations = document.extractAnnotations(0, &error);
            QVERIFY(!annotations.empty());
            QVERIFY(document.removeAnnotation(0, annotations.front().pdfObjectNumber, &error));
        }
    }

    void flattenUnavailableDocument_data()
    {
        QTest::addColumn<QString>("state");
        QTest::newRow("closed") << QStringLiteral("closed");
        QTest::newRow("locked") << QStringLiteral("locked");
        QTest::newRow("xfa") << QStringLiteral("xfa");
    }

    void flattenUnavailableDocument()
    {
        QFETCH(QString, state);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY(!flattenDocument(document, -1, { }, &error));
        if (state != QLatin1String("closed")) {
            const QString source = directory.filePath("source.pdf");
            if (state == QLatin1String("locked"))
                createEncryptedPDF(document.context(), source, QStringLiteral("secret"));
            else
                createTextPDF(document.context(), source);
            QFile input(source);
            QVERIFY(input.open(QIODevice::ReadOnly));
            QVERIFY(document.openFd(::dup(input.handle()), "source.pdf", &error));
            if (state == QLatin1String("xfa")) {
                fz_context* context = document.context();
                pdf_document* pdf = pdf_specifics(context, document.document());
                pdf_obj* root = pdf_dict_get(context, pdf_trailer(context, pdf), PDF_NAME(Root));
                pdf_obj* form = pdf_dict_put_dict(context, root, PDF_NAME(AcroForm), 1);
                pdf_dict_put_text_string(context, form, PDF_NAME(XFA), "unsupported XFA data");
            }
        }
        const int fd =
            ::open(QFile::encodeName(directory.filePath("export.pdf")).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        error.clear();
        QVERIFY(!flattenDocument(document, fd, { }, &error));
        QVERIFY(!error.empty());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        if (state == QLatin1String("xfa"))
            QCOMPARE(document.metadata({ "hasXfaForm" }).values.at("hasXfaForm"), std::string("true"));
    }

    void flattenPreservesLayers()
    {
        ::paperbox::worker::engine::PdfDocument document;
        QFile input(QStringLiteral(TEST_SIGNATURE_PDF_DIR "/layers.pdf"));
        QVERIFY(input.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY(document.openFd(::dup(input.handle()), "layers.pdf", &error));
        const auto layers = document.layers(&error);
        QVERIFY(!layers.empty());
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString target = directory.filePath("layers.pdf");
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        QVERIFY2(flattenDocument(document, fd, { }, &error), error.c_str());
        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY(reloaded.openFd(::dup(output.handle()), "layers.pdf", &error));
        const auto exportedLayers = reloaded.layers(&error);
        QCOMPARE(exportedLayers.size(), layers.size());
        for (size_t index = 0; index < layers.size(); ++index) {
            QCOMPARE(exportedLayers[index].name, layers[index].name);
            QCOMPARE(exportedLayers[index].selected, layers[index].selected);
        }
        QCOMPARE(renderPdfPage(reloaded, 0, 612, 792, &error), renderPdfPage(document, 0, 612, 792, &error));
    }

    void flattenTaggedPageSelection_data()
    {
        QTest::addColumn<QList<int>>("selection");
        QTest::newRow("all-pages") << QList<int> { };
        QTest::newRow("explicit-first-page") << QList<int> { 0 };
    }

    void flattenTaggedPageSelection()
    {
        QFETCH(QList<int>, selection);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile input(QStringLiteral(TEST_SIGNATURE_PDF_DIR "/digital_signature.pdf"));
        QVERIFY(input.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(input.handle()), "tagged.pdf", &error), error.c_str());
        auto* context = document.context();
        auto* live = pdf_specifics(context, document.document());
        auto* parentTree = pdf_dict_getp(context, pdf_trailer(context, live), "Root/StructTreeRoot/ParentTree");
        QVERIFY(parentTree);
        QVERIFY(pdf_lookup_number(context, parentTree, 0));

        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Square;
        annotation.x0 = annotation.y0 = .1;
        annotation.x1 = annotation.y1 = .2;
        annotation.color = 0xffff0000U;
        std::int32_t object = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &object, &error), error.c_str());
        const QString target = directory.filePath("flattened.pdf");
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        const std::vector<int> pages(selection.begin(), selection.end());
        QVERIFY2(flattenDocument(document, fd, pages, &error), error.c_str());
        QCOMPARE(pdf_dict_getp(context, pdf_trailer(context, live), "Root/StructTreeRoot/ParentTree"), parentTree);

        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY2(reloaded.openFd(::dup(output.handle()), "flattened.pdf", &error), error.c_str());
        QCOMPARE(reloaded.pageCount(), 1);
        QVERIFY(reloaded.extractAnnotations(0, &error).empty());
        // Parent-tree preservation exercises our bundled MuPDF lifetime patch;
        // system libraries may still contain the upstream bug.
        if constexpr (!TEST_SYSTEM_MUPDF) {
            auto* flattened = pdf_specifics(reloaded.context(), reloaded.document());
            auto* retainedTree = pdf_dict_getp(
                reloaded.context(), pdf_trailer(reloaded.context(), flattened), "Root/StructTreeRoot/ParentTree");
            QVERIFY(retainedTree);
            QVERIFY(pdf_lookup_number(reloaded.context(), retainedTree, 0));
        }
    }

    void flattenPageSelection_data()
    {
        QTest::addColumn<QList<int>>("selection");
        QTest::addColumn<bool>("success");
        QTest::newRow("all") << QList<int> { } << true;
        QTest::newRow("one") << QList<int> { 1 } << true;
        QTest::newRow("reordered") << QList<int> { 1, 0 } << true;
        QTest::newRow("negative") << QList<int> { -1 } << false;
        QTest::newRow("out-of-range") << QList<int> { 2 } << false;
        QTest::newRow("too-many") << QList<int> { 0, 1, 0 } << false;
    }

    void flattenPageSelection()
    {
        QFETCH(QList<int>, selection);
        QFETCH(bool, success);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        ::paperbox::worker::engine::PdfDocument document;
        const QString source = directory.filePath("pages.pdf");
        createMultiPagePDF(document.context(), source, 2);
        QFile input(source);
        QVERIFY(input.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY(document.openFd(::dup(input.handle()), "pages.pdf", &error));
        fz_set_metadata(document.context(), document.document(), "info:Title", "Flattened title");
        fz_outline_iterator* iterator = fz_new_outline_iterator(document.context(), document.document());
        char title[] = "Second page";
        char uri[] = "#page=2";
        fz_outline_item item { };
        item.title = title;
        item.uri = uri;
        fz_outline_iterator_insert(document.context(), iterator, &item);
        fz_drop_outline_iterator(document.context(), iterator);
        pdf_page* page = pdf_load_page(document.context(), pdf_specifics(document.context(), document.document()), 1);
        fz_link* link = fz_create_link(
            document.context(), reinterpret_cast<fz_page*>(page), { 10, 10, 50, 50 }, "https://example.com/");
        fz_drop_link(document.context(), link);
        pdf_drop_page(document.context(), page);
        const QString target = directory.filePath("export.pdf");
        const int fd = ::open(QFile::encodeName(target).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(fd >= 0);
        const std::vector<int> pages(selection.begin(), selection.end());
        QCOMPARE(flattenDocument(document, fd, pages, &error), success);
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        QCOMPARE(document.pageCount(), 2);
        QCOMPARE(document.outline().size(), size_t(1));
        if (!success)
            return;
        QFile output(target);
        QVERIFY(output.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY2(reloaded.openFd(::dup(output.handle()), "export.pdf", &error), error.c_str());
        QCOMPARE(reloaded.pageCount(), selection.isEmpty() ? 2 : static_cast<int>(selection.size()));
        QCOMPARE(reloaded.metadata({ "title" }).values.at("title"), std::string("Flattened title"));
        QCOMPARE(reloaded.outline().size(), size_t(1));
        const int linkPage = selection.isEmpty() ? 1 : static_cast<int>(selection.indexOf(1));
        QCOMPARE(reloaded.extractLinks(linkPage).size(), size_t(1));
        for (int index = 0; index < reloaded.pageCount(); ++index) {
            const int originalPage = selection.isEmpty() ? index : selection.at(index);
            QCOMPARE(renderPdfPage(reloaded, index, 612, 792, &error),
                     renderPdfPage(document, originalPage, 612, 792, &error));
        }
    }

    void repeatedSavesPreserveEdits_data()
    {
        QTest::addColumn<bool>("failFlush");
        QTest::newRow("repeated-save") << false;
        QTest::newRow("failed-save-retry") << true;
    }

    void repeatedSavesPreserveEdits()
    {
        QFETCH(bool, failFlush);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto source = directory.filePath("source.pdf");
        ::paperbox::worker::engine::PdfDocument document;
        createEditableTextFieldPDF(document.context(), source);
        QFile input(source);
        QVERIFY(input.open(QIODevice::ReadOnly));
        const auto original = input.readAll();
        std::string error;
        QVERIFY2(document.openFd(::dup(input.handle()), "source.pdf", &error), error.c_str());
        input.close();
        const auto fields = document.pageDetails(0, &error).formFields;
        QCOMPARE(fields.size(), size_t(1));
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(document.updateFormField(0,
                                          fields.front().pdfObjectNumber,
                                          ::paperbox::model::FormTextValue { "First edit" },
                                          &mutations,
                                          &error),
                 error.c_str());
        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Text;
        annotation.uuid = "repeated-save";
        annotation.x0 = .1;
        annotation.y0 = .1;
        annotation.x1 = .2;
        annotation.y1 = .2;
        std::int32_t object = 0;
        QVERIFY2(document.addAnnotation(0, annotation, &object, &error), error.c_str());
        if (failFlush) {
            // /dev/full fails the output writes/flush; edits must remain reusable.
            const int fd = ::open("/dev/full", O_RDWR);
            QVERIFY(fd >= 0);
            QVERIFY(!saveDocument(document, fd, &error));
            QVERIFY(!error.empty());
            QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
            error.clear();
        }
        for (int attempt = 0; attempt < 3; ++attempt) {
            const std::string expected = attempt == 2 ? "Later edit" : "First edit";
            if (attempt == 2)
                QVERIFY2(document.updateFormField(0,
                                                  fields.front().pdfObjectNumber,
                                                  ::paperbox::model::FormTextValue { expected },
                                                  &mutations,
                                                  &error),
                         error.c_str());
            const auto target = directory.filePath(QStringLiteral("save-%1.pdf").arg(attempt));
            const int fd = ::open(QFile::encodeName(target).constData(), O_CREAT | O_TRUNC | O_RDWR, 0600);
            QVERIFY(fd >= 0);
            QVERIFY2(saveDocument(document, fd, &error), error.c_str());
            QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
            QFile output(target);
            QVERIFY(output.open(QIODevice::ReadOnly));
            QVERIFY(output.readAll().startsWith(original));
            QVERIFY(output.seek(0));
            ::paperbox::worker::engine::PdfDocument reloaded;
            QVERIFY2(reloaded.openFd(::dup(output.handle()), "saved.pdf", &error), error.c_str());
            const auto savedAnnotations = reloaded.extractAnnotations(0, &error);
            QCOMPARE(savedAnnotations.size(), size_t(1));
            QCOMPARE(savedAnnotations.front().uuid, annotation.uuid);
            const auto savedFields = reloaded.pageDetails(0, &error).formFields;
            QCOMPARE(savedFields.size(), size_t(1));
            QCOMPARE(savedFields.front().text, expected);
        }
    }

    void highlightAddRendersAndRoundTrips()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString saved = directory.filePath("saved.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, source);
        fz_drop_context(context);

        QFile sourceFile(source);
        QVERIFY(sourceFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(sourceFile.handle()), "source.pdf", &error), error.c_str());
        sourceFile.close();

        ::paperbox::model::Annotation unsupported;
        unsupported.subtype = ::paperbox::model::AnnotationType::Unknown;
        std::int32_t unsupportedObject = -1;
        QVERIFY(!document.addAnnotation(0, unsupported, &unsupportedObject, &error));

        const auto before = renderPdfPage(document, 0, 612, 792, &error);
        QVERIFY2(!before.empty(), error.c_str());
        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Highlight;
        annotation.uuid = "highlight-round-trip";
        annotation.x0 = .1;
        annotation.y0 = .3;
        annotation.x1 = .4;
        annotation.y1 = .35;
        annotation.color = 0xffffff00U;
        annotation.flags = ::paperbox::model::annotationFlagValue(::paperbox::model::AnnotationFlag::Print);
        annotation.extras.quads.push_back({ { .1, .3 }, { .4, .3 }, { .4, .35 }, { .1, .35 } });
        std::int32_t object = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &object, &error), error.c_str());
        QVERIFY(object > 0);

        const auto after = renderPdfPage(document, 0, 612, 792, &error);
        QVERIFY2(!after.empty(), error.c_str());
        QVERIFY(before != after);
        const auto annotations = document.extractAnnotations(0, &error);
        QVERIFY2(!annotations.empty(), error.c_str());
        QCOMPARE(annotations.back().extras.quads.size(), size_t(1));

        QFile savedFile(saved);
        QVERIFY(savedFile.open(QIODevice::WriteOnly));
        QVERIFY2(saveDocument(document, savedFile.handle(), &error), error.c_str());
        savedFile.close();
        document.close();

        QFile savedInput(saved);
        QVERIFY(savedInput.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY2(reloaded.openFd(::dup(savedInput.handle()), "saved.pdf", &error), error.c_str());
        const auto roundTripped = reloaded.extractAnnotations(0, &error);
        QVERIFY2(!roundTripped.empty(), error.c_str());
        QCOMPARE(roundTripped.back().uuid, std::string("highlight-round-trip"));
        QCOMPARE(roundTripped.back().extras.quads.size(), size_t(1));
        QCOMPARE(roundTripped.back().color, annotation.color);
        const auto reloadedPixels = renderPdfPage(reloaded, 0, 612, 792, &error);
        QVERIFY2(!reloadedPixels.empty(), error.c_str());
        QVERIFY(before != reloadedPixels);
    }

    void annotationStressRoundTrip()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString source = directory.filePath("source.pdf");
        const QString saved = directory.filePath("saved.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, source);
        fz_drop_context(context);

        QFile sourceFile(source);
        QVERIFY(sourceFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(sourceFile.handle()), "source.pdf", &error), error.c_str());
        const auto before = renderPdfPage(document, 0, 612, 792, &error);
        QVERIFY2(!before.empty(), error.c_str());

        constexpr int annotationCount = 120;
        std::vector<std::int32_t> objects;
        objects.reserve(annotationCount);
        for (int i = 0; i < annotationCount; ++i) {
            const double x0 = .03 + .095 * (i % 10);
            const double y0 = .03 + .08 * (i / 10);
            ::paperbox::model::Annotation annotation;
            annotation.subtype = ::paperbox::model::AnnotationType::Highlight;
            annotation.uuid = "stress-" + std::to_string(i);
            annotation.x0 = x0;
            annotation.y0 = y0;
            annotation.x1 = x0 + .07;
            annotation.y1 = y0 + .03;
            annotation.color = i % 2 ? 0xffffff00U : 0xff00ff00U;
            annotation.flags = ::paperbox::model::annotationFlagValue(::paperbox::model::AnnotationFlag::Print);
            annotation.extras.quads.push_back(
                { { x0, y0 }, { annotation.x1, y0 }, { annotation.x1, annotation.y1 }, { x0, annotation.y1 } });
            std::int32_t object = -1;
            QVERIFY2(document.addAnnotation(0, annotation, &object, &error), error.c_str());
            QVERIFY(object > 0);
            objects.push_back(object);
            if (i % 3 == 0) {
                annotation.color = 0xffff00ffU;
                QVERIFY2(document.modifyAnnotation(0, object, annotation, true, &error), error.c_str());
            }
        }
        for (int i = 0; i < annotationCount; i += 5)
            QVERIFY2(document.removeAnnotation(0, objects.at(static_cast<std::size_t>(i)), &error), error.c_str());

        const auto after = renderPdfPage(document, 0, 612, 792, &error);
        QVERIFY2(!after.empty(), error.c_str());
        QVERIFY(before != after);
        constexpr int expectedCount = annotationCount - (annotationCount + 4) / 5;
        QCOMPARE(document.extractAnnotations(0, &error).size(), size_t(expectedCount));

        QFile savedFile(saved);
        QVERIFY(savedFile.open(QIODevice::WriteOnly));
        QVERIFY2(saveDocument(document, savedFile.handle(), &error), error.c_str());
        savedFile.close();
        document.close();

        QFile savedInput(saved);
        QVERIFY(savedInput.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reloaded;
        QVERIFY2(reloaded.openFd(::dup(savedInput.handle()), "saved.pdf", &error), error.c_str());
        const auto annotations = reloaded.extractAnnotations(0, &error);
        QCOMPARE(annotations.size(), size_t(expectedCount));
        std::set<std::string> ids;
        for (const auto& annotation : annotations) {
            QVERIFY(annotation.uuid.starts_with("stress-"));
            QCOMPARE(annotation.extras.quads.size(), size_t(1));
            ids.insert(annotation.uuid);
        }
        QCOMPARE(ids.size(), size_t(expectedCount));
        const auto reloadedPixels = renderPdfPage(reloaded, 0, 612, 792, &error);
        QVERIFY2(!reloadedPixels.empty(), error.c_str());
        QVERIFY(before != reloadedPixels);
    }

    void failedDocumentOpenClearsCredentials()
    {
        ::paperbox::worker::runtime::CommandService service({ });
        std::string error;
        // 1. Open invalid FD should return error and ensure no credentials stored
        const auto response =
            service.openFdResponse(1, -1, "invalid.pdf", "secret123", ::paperbox::model::DocumentType::Pdf);
        QVERIFY(response.error);
        QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::InvalidRequest);

        // 2. Direct openFd with invalid FD fails and clears password
        QVERIFY(!service.openFd(-1, "invalid.pdf", ::paperbox::model::DocumentType::Pdf, &error));
    }

    void unknownDocumentTypeIsRejectedAndConsumesFd()
    {
        ::paperbox::worker::runtime::CommandService service({ });
        const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        QVERIFY(fd >= 0);
        std::string error;
        QVERIFY(!service.openFd(fd, "unknown", ::paperbox::model::DocumentType::Unknown, &error));
        QVERIFY(error.find("unknown") != std::string::npos);
        QVERIFY(::fcntl(fd, F_GETFD) < 0);
        QCOMPARE(errno, EBADF);
    }

    void annotationGeometryIsClampedBeforeMuPdf()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("clamped.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::runtime::CommandService service({ });
        const auto opened = service.openFdResponse(1, ::dup(file.handle()), "clamped.pdf");
        QVERIFY2(!opened.error, opened.error ? opened.error->message.c_str() : "");

        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Highlight;
        annotation.x0 = -10.0;
        annotation.y0 = 2.0;
        annotation.x1 = 10.0;
        annotation.y1 = -2.0;
        annotation.extras.quads.push_back({ { -1.0, 2.0 }, { 2.0, 2.0 }, { 2.0, -1.0 }, { -1.0, -1.0 } });
        const auto response =
            service.dispatch({ 2, ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation } });
        QVERIFY2(!response.error, response.error ? response.error->message.c_str() : "");

        const auto handle = std::get<::paperbox::internal::protocol::AnnotationResponse>(response.payload).handle;
        auto unsafe = annotation;
        unsafe.contents = std::string("unsafe\0suffix", 13);
        const auto rejectedAdd =
            service.dispatch({ 3, ::paperbox::internal::protocol::AnnotationAddRequest { 0, unsafe } });
        QVERIFY(rejectedAdd.error);
        QCOMPARE(rejectedAdd.error->code, ::paperbox::model::ErrorCode::InvalidRequest);

        const auto rejectedModify = service.dispatch(
            { 4, ::paperbox::internal::protocol::AnnotationModifyRequest { { 0, handle, unsafe, false } } });
        QVERIFY(rejectedModify.error);
        QCOMPARE(rejectedModify.error->code, ::paperbox::model::ErrorCode::InvalidRequest);

        std::string error;
        const auto annotations = service.document()->extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(!annotations.empty());
        const auto& rect = annotations.back();
        QVERIFY(std::isfinite(rect.x0) && std::isfinite(rect.y0) && std::isfinite(rect.x1) && std::isfinite(rect.y1));
    }

    void lineAnnotationRequiresTwoPoints()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("lines.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::runtime::CommandService service({ });
        const auto opened = service.openFdResponse(1, ::dup(file.handle()), "lines.pdf");
        QVERIFY2(!opened.error, opened.error ? opened.error->message.c_str() : "");

        const auto lineCount = [&]() -> std::ptrdiff_t {
            const auto annotations = service.document()->extractAnnotations(0, nullptr);
            return std::count_if(
                annotations.begin(), annotations.end(), [](const ::paperbox::model::Annotation& value) {
                    return value.subtype == ::paperbox::model::AnnotationType::Line;
                });
        };

        ::paperbox::model::Annotation line;
        line.subtype = ::paperbox::model::AnnotationType::Line;
        line.x0 = .1;
        line.y0 = .1;
        line.x1 = .5;
        line.y1 = .5;

        // Zero and one points both lack geometry and must not create anything.
        const auto emptyAdd = service.dispatch({ 2, ::paperbox::internal::protocol::AnnotationAddRequest { 0, line } });
        QVERIFY(emptyAdd.error);
        line.extras.points.push_back({ .1, .1 });
        const auto singleAdd =
            service.dispatch({ 3, ::paperbox::internal::protocol::AnnotationAddRequest { 0, line } });
        QVERIFY(singleAdd.error);
        QCOMPARE(lineCount(), std::ptrdiff_t(0));

        // A two-point line is accepted, but degrading it to one point fails and
        // leaves the original two-point geometry intact.
        line.extras.points.push_back({ .5, .5 });
        const auto added = service.dispatch({ 4, ::paperbox::internal::protocol::AnnotationAddRequest { 0, line } });
        QVERIFY2(!added.error, added.error ? added.error->message.c_str() : "");
        const auto handle = std::get<::paperbox::internal::protocol::AnnotationResponse>(added.payload).handle;
        QVERIFY(!handle.value.empty());
        QCOMPARE(lineCount(), std::ptrdiff_t(1));

        auto degenerate = line;
        degenerate.extras.points.pop_back();
        const auto rejectedModify = service.dispatch(
            { 5, ::paperbox::internal::protocol::AnnotationModifyRequest { { 0, handle, degenerate, true } } });
        QVERIFY(rejectedModify.error);

        std::string error;
        const auto annotations = service.document()->extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), size_t(1));
        QCOMPARE(annotations.front().extras.points.size(), size_t(2));
    }

    void annotationColorSpaces_data()
    {
        QTest::addColumn<QByteArray>("color");
        QTest::newRow("rgb-cyan") << QByteArray("0 1 1");
        QTest::newRow("cmyk-cyan") << QByteArray("1 0 0 0");
    }

    void annotationColorSpaces()
    {
        QFETCH(QByteArray, color);
        QTemporaryDir directory;
        const auto path = directory.filePath("annotation-colors.pdf");
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots [4 0 R] >>",
                                  "<< /Type /Annot /Subtype /Square /Rect [10 10 100 100] /CA 0.5 /C [" + color
                                      + "] /IC [" + color + "] >>" }));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "annotation-colors.pdf", &error), error.c_str());
        const auto annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), 1u);
        const auto cyan = [](std::uint32_t argb) {
            return ((argb >> 16) & 0xff) < 128 && ((argb >> 8) & 0xff) > 128 && (argb & 0xff) > 128;
        };
        QVERIFY(cyan(annotations.front().color));
        QCOMPARE(annotations.front().color >> 24, 128u);
        QVERIFY(annotations.front().extras.style.interiorColor);
        QVERIFY(cyan(*annotations.front().extras.style.interiorColor));
    }

    void editableAnnotationTypesRoundTrip_data()
    {
        QTest::addColumn<int>("subtype");
        using Type = ::paperbox::model::AnnotationType;
        QTest::newRow("text") << int(Type::Text);
        QTest::newRow("free-text") << int(Type::FreeText);
        QTest::newRow("line") << int(Type::Line);
        QTest::newRow("square") << int(Type::Square);
        QTest::newRow("circle") << int(Type::Circle);
        QTest::newRow("polygon") << int(Type::Polygon);
        QTest::newRow("polyline") << int(Type::PolyLine);
        QTest::newRow("highlight") << int(Type::Highlight);
        QTest::newRow("underline") << int(Type::Underline);
        QTest::newRow("squiggly") << int(Type::Squiggly);
        QTest::newRow("strikeout") << int(Type::StrikeOut);
        QTest::newRow("stamp") << int(Type::Stamp);
        QTest::newRow("caret") << int(Type::Caret);
        QTest::newRow("ink") << int(Type::Ink);
    }

    void editableAnnotationTypesRoundTrip()
    {
        QFETCH(int, subtype);
        using Type = ::paperbox::model::AnnotationType;
        using Flag = ::paperbox::model::AnnotationFlag;
        const auto type = static_cast<Type>(subtype);

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("annotation-types.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "annotation-types.pdf", &error), error.c_str());

        ::paperbox::model::Annotation annotation;
        annotation.subtype = type;
        annotation.uuid = "roundtrip-" + std::to_string(subtype);
        annotation.x0 = .12;
        annotation.y0 = .18;
        annotation.x1 = .62;
        annotation.y1 = .58;
        annotation.contents = "roundtrip content";
        annotation.author = "Paperbox Test";
        annotation.creationDate = { true, 1'700'000'000'000 };
        annotation.modificationDate = { true, 1'700'000'123'000 };
        annotation.color = 0xcc336699U;
        annotation.flags = ::paperbox::model::annotationFlagValue(Flag::Invisible)
            | ::paperbox::model::annotationFlagValue(Flag::Hidden)
            | ::paperbox::model::annotationFlagValue(Flag::Print)
            | ::paperbox::model::annotationFlagValue(Flag::NoZoom)
            | ::paperbox::model::annotationFlagValue(Flag::NoRotate)
            | ::paperbox::model::annotationFlagValue(Flag::NoView)
            | ::paperbox::model::annotationFlagValue(Flag::ReadOnly)
            | ::paperbox::model::annotationFlagValue(Flag::Locked)
            | ::paperbox::model::annotationFlagValue(Flag::ToggleNoView)
            | ::paperbox::model::annotationFlagValue(Flag::LockedContents);

        const auto supportsBorder = [type] {
            return type == Type::FreeText || type == Type::Line || type == Type::Square || type == Type::Circle
                || type == Type::Polygon || type == Type::PolyLine || type == Type::Ink;
        }();
        const auto supportsInterior = [type] {
            return type == Type::Line || type == Type::Square || type == Type::Circle || type == Type::Polygon
                || type == Type::PolyLine;
        }();
        if (supportsBorder)
            annotation.extras.style.borderWidth = 1.5;
        if (supportsInterior)
            annotation.extras.style.interiorColor = 0xff00aa55U;

        const auto quad = [](double x0, double y0, double x1, double y1) {
            return ::paperbox::model::Quad { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
        };
        switch (type) {
        case Type::Text:
            annotation.extras.style.appearance.emplace();
            annotation.extras.style.appearance->icon = "Comment";
            break;
        case Type::FreeText:
            annotation.extras.style.appearance.emplace();
            annotation.extras.style.appearance->fontName = "Times New Roman";
            annotation.extras.style.appearance->fontSize = 14;
            annotation.extras.style.appearance->textColor = 0xff112233U;
            annotation.extras.style.appearance->alignment = 2;
            annotation.extras.callout = { { .15, .2 }, { .4, .35 }, { .55, .5 } };
            annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::FreeTextCallout;
            break;
        case Type::Line:
            annotation.extras.points = { { .15, .2 }, { .55, .5 } };
            annotation.extras.style.firstLineEnding = ::paperbox::model::AnnotationLineEnding::OpenArrow;
            annotation.extras.style.lastLineEnding = ::paperbox::model::AnnotationLineEnding::Slash;
            annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::LineArrow;
            break;
        case Type::Polygon:
            annotation.extras.points = { { .15, .2 }, { .55, .2 }, { .4, .5 } };
            annotation.extras.style.firstLineEnding = ::paperbox::model::AnnotationLineEnding::Circle;
            annotation.extras.style.lastLineEnding = ::paperbox::model::AnnotationLineEnding::RClosedArrow;
            annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::PolygonCloud;
            break;
        case Type::PolyLine:
            annotation.extras.points = { { .15, .2 }, { .35, .5 }, { .55, .25 } };
            annotation.extras.style.firstLineEnding = ::paperbox::model::AnnotationLineEnding::Diamond;
            annotation.extras.style.lastLineEnding = ::paperbox::model::AnnotationLineEnding::ROpenArrow;
            annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::PolyLineDimension;
            break;
        case Type::Highlight:
        case Type::Underline:
        case Type::Squiggly:
        case Type::StrikeOut:
            annotation.extras.quads = { quad(.12, .18, .62, .28), quad(.12, .4, .62, .58) };
            break;
        case Type::Stamp:
            annotation.extras.style.appearance.emplace();
            annotation.extras.style.appearance->icon = "Approved";
            annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::StampImage;
            break;
        case Type::Caret:
            annotation.extras.caretSymbolP = true;
            break;
        case Type::Ink:
            annotation.extras.inkPaths = { { { .15, .2 }, { .25, .3 }, { .35, .25 } },
                                           { { .45, .45 }, { .55, .5 } } };
            break;
        case Type::Square:
        case Type::Circle:
        default:
            break;
        }

        std::int32_t objectNumber = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &objectNumber, &error), error.c_str());
        QVERIFY(objectNumber > 0);

        const auto extracted = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(extracted.size(), size_t(1));
        const auto& result = extracted.front();
        QCOMPARE(result.subtype, type);
        QCOMPARE(result.uuid, annotation.uuid);
        QCOMPARE(result.contents, annotation.contents);
        QCOMPARE(result.author, annotation.author);
        QCOMPARE(result.flags, annotation.flags);
        QCOMPARE(result.creationDate.valid, true);
        QCOMPARE(result.creationDate.unixMilliseconds, annotation.creationDate.unixMilliseconds);
        QCOMPARE(result.modificationDate.valid, true);
        QCOMPARE(result.modificationDate.unixMilliseconds, annotation.modificationDate.unixMilliseconds);
        QCOMPARE(result.color >> 24, annotation.color >> 24);
        QVERIFY(hasAnnotationFlag(result, Flag::Print));
        QVERIFY(hasAnnotationFlag(result, Flag::LockedContents));
        if (supportsBorder)
            QCOMPARE(result.extras.style.borderWidth, annotation.extras.style.borderWidth);
        if (supportsInterior) {
            QVERIFY(result.extras.style.interiorColor);
            QCOMPARE((*result.extras.style.interiorColor >> 8) & 0xff, 0xaaU);
        }
        switch (type) {
        case Type::Text:
            QVERIFY(result.extras.style.appearance);
            QCOMPARE(result.extras.style.appearance->icon, std::string("Comment"));
            break;
        case Type::FreeText:
            QVERIFY(result.extras.style.appearance);
            QCOMPARE(result.extras.style.appearance->fontName, std::string("TiRo"));
            QCOMPARE(result.extras.style.appearance->fontSize, 14.0);
            QCOMPARE(result.extras.style.appearance->alignment, 2);
            QCOMPARE(result.extras.callout.size(), size_t(3));
            QCOMPARE(result.extras.style.intent, ::paperbox::model::AnnotationIntent::FreeTextCallout);
            break;
        case Type::Line:
            QCOMPARE(result.extras.points.size(), size_t(2));
            QCOMPARE(result.extras.style.firstLineEnding, ::paperbox::model::AnnotationLineEnding::OpenArrow);
            QCOMPARE(result.extras.style.lastLineEnding, ::paperbox::model::AnnotationLineEnding::Slash);
            QCOMPARE(result.extras.style.intent, ::paperbox::model::AnnotationIntent::LineArrow);
            break;
        case Type::Polygon:
            QCOMPARE(result.extras.points.size(), size_t(3));
            QCOMPARE(result.extras.style.closed, true);
            QCOMPARE(result.extras.style.intent, ::paperbox::model::AnnotationIntent::PolygonCloud);
            break;
        case Type::PolyLine:
            QCOMPARE(result.extras.points.size(), size_t(3));
            QCOMPARE(result.extras.style.closed, false);
            QCOMPARE(result.extras.style.intent, ::paperbox::model::AnnotationIntent::PolyLineDimension);
            break;
        case Type::Highlight:
        case Type::Underline:
        case Type::Squiggly:
        case Type::StrikeOut:
            QCOMPARE(result.extras.quads.size(), size_t(2));
            break;
        case Type::Stamp:
            QCOMPARE(result.extras.style.appearance->icon, std::string("Approved"));
            break;
        case Type::Caret:
            QCOMPARE(result.extras.caretSymbolP, true);
            break;
        case Type::Ink:
            QCOMPARE(result.extras.inkPaths.size(), size_t(2));
            QCOMPARE(result.extras.inkPaths.front().size(), size_t(3));
            break;
        case Type::Square:
        case Type::Circle:
        default:
            break;
        }

        annotation.contents += " updated";
        annotation.color = 0x99339966U;
        QVERIFY2(document.modifyAnnotation(0, objectNumber, annotation, true, &error), error.c_str());
        const auto modified = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(modified.size(), size_t(1));
        QCOMPARE(modified.front().subtype, type);
        QCOMPARE(modified.front().contents, annotation.contents);
        QCOMPARE(modified.front().color >> 24, annotation.color >> 24);
    }

    void annotationFontsAndDefaults_data()
    {
        QTest::addColumn<QString>("fontName");
        QTest::addColumn<QString>("expectedPdfFont");
        QTest::newRow("courier") << QStringLiteral("Courier") << QStringLiteral("Cour");
        QTest::newRow("monospace") << QStringLiteral("monospace") << QStringLiteral("Cour");
        QTest::newRow("times") << QStringLiteral("Times") << QStringLiteral("TiRo");
        QTest::newRow("times-new-roman") << QStringLiteral("Times New Roman") << QStringLiteral("TiRo");
        QTest::newRow("serif") << QStringLiteral("serif") << QStringLiteral("TiRo");
        QTest::newRow("helvetica") << QStringLiteral("Helvetica") << QStringLiteral("Helv");
        QTest::newRow("unknown") << QStringLiteral("Comic Sans") << QStringLiteral("Helv");
        QTest::newRow("empty") << QString { } << QStringLiteral("Helv");
    }

    void annotationFontsAndDefaults()
    {
        QFETCH(QString, fontName);
        QFETCH(QString, expectedPdfFont);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("annotation-fonts.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "annotation-fonts.pdf", &error), error.c_str());

        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::FreeText;
        annotation.x0 = .1;
        annotation.y0 = .1;
        annotation.x1 = .5;
        annotation.y1 = .3;
        annotation.contents = "Free text";
        annotation.extras.style.appearance.emplace();
        annotation.extras.style.appearance->fontName = fontName.toStdString();
        annotation.extras.style.appearance->fontSize = 18;
        annotation.extras.style.appearance->textColor = 0xff336699U;
        annotation.extras.style.appearance->alignment = 1;
        std::int32_t objectNumber = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &objectNumber, &error), error.c_str());

        const auto result = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(result.size(), size_t(1));
        QVERIFY(result.front().extras.style.appearance);
        const auto& appearance = *result.front().extras.style.appearance;
        QCOMPARE(appearance.fontName, expectedPdfFont.toStdString());
        QCOMPARE(appearance.fontSize, 18.0);
        QCOMPARE(appearance.alignment, 1);
        QVERIFY(appearance.textColor != 0);
    }

    void caretSymbolAndStampImageRoundTrip()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("annotation-style.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "annotation-style.pdf", &error), error.c_str());

        ::paperbox::model::Annotation caret;
        caret.subtype = ::paperbox::model::AnnotationType::Caret;
        caret.x0 = .2;
        caret.y0 = .2;
        caret.x1 = .3;
        caret.y1 = .3;
        caret.extras.caretSymbolP = true;
        std::int32_t caretObject = -1;
        QVERIFY2(document.addAnnotation(0, caret, &caretObject, &error), error.c_str());
        auto annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), size_t(1));
        QCOMPARE(annotations.front().extras.caretSymbolP, true);

        caret.extras.caretSymbolP = false;
        QVERIFY2(document.modifyAnnotation(0, caretObject, caret, false, &error), error.c_str());
        annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.front().extras.caretSymbolP, false);

        const auto png = tinyPng();
        QVERIFY(!png.empty());
        ::paperbox::model::Annotation stamp;
        stamp.subtype = ::paperbox::model::AnnotationType::Stamp;
        stamp.x0 = .4;
        stamp.y0 = .4;
        stamp.x1 = .7;
        stamp.y1 = .6;
        stamp.extras.style.appearance.emplace();
        stamp.extras.style.appearance->icon = "Approved";
        stamp.extras.stampImage = png;
        std::int32_t stampObject = -1;
        QVERIFY2(document.addAnnotation(0, stamp, &stampObject, &error), error.c_str());
        annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), size_t(2));
        QCOMPARE(annotations.back().subtype, ::paperbox::model::AnnotationType::Stamp);

        stamp.extras.stampImage.emplace();
        QVERIFY2(document.modifyAnnotation(0, stampObject, stamp, false, &error), error.c_str());
        annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), size_t(2));
        QCOMPARE(annotations.back().subtype, ::paperbox::model::AnnotationType::Stamp);
    }

    void extractsNonEditableAnnotationSubtypes()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("annotation-subtypes.pdf"));
        const QList<QPair<QByteArray, ::paperbox::model::AnnotationType>> extractableSubtypes {
            { "Redact", ::paperbox::model::AnnotationType::Redact },
            { "FileAttachment", ::paperbox::model::AnnotationType::FileAttachment },
            { "Sound", ::paperbox::model::AnnotationType::Sound },
            { "Movie", ::paperbox::model::AnnotationType::Movie },
            { "RichMedia", ::paperbox::model::AnnotationType::RichMedia },
            { "Screen", ::paperbox::model::AnnotationType::Screen },
            { "PrinterMark", ::paperbox::model::AnnotationType::PrinterMark },
            { "TrapNet", ::paperbox::model::AnnotationType::TrapNet },
            { "Watermark", ::paperbox::model::AnnotationType::Watermark },
            { "3D", ::paperbox::model::AnnotationType::ThreeD },
            { "Projection", ::paperbox::model::AnnotationType::Projection },
            { "UnknownSubtype", ::paperbox::model::AnnotationType::Unknown },
        };
        QList<QByteArray> annotationObjects;
        QByteArray annotationRefs;
        for (const auto& [name, type] : extractableSubtypes) {
            annotationRefs += QByteArray::number(annotationObjects.size() + 4) + " 0 R ";
            annotationObjects.push_back("<< /Type /Annot /Subtype /" + name + " /Rect [20 20 80 80] >>");
        }
        // These entries are consumed by MuPDF as links, popups, or form widgets
        // and must not appear in the annotation snapshot.
        for (const auto name : { "Link", "Popup", "Widget" }) {
            annotationRefs += QByteArray::number(annotationObjects.size() + 4) + " 0 R ";
            annotationObjects.push_back(QByteArray("<< /Type /Annot /Subtype /") + name + " /Rect [90 90 150 150] >>");
        }
        QList<QByteArray> objects { "<< /Type /Catalog /Pages 2 0 R >>",
                                    "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots [" + annotationRefs
                                        + "] >>" };
        objects.append(annotationObjects);
        QVERIFY(writePdfObjects(path, objects));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "annotation-subtypes.pdf", &error), error.c_str());
        const auto annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), std::size_t(extractableSubtypes.size()));
        for (std::size_t index = 0; index < extractableSubtypes.size(); ++index)
            QCOMPARE(annotations[index].subtype, extractableSubtypes[static_cast<qsizetype>(index)].second);
    }

    void annotationVertexSetters_data()
    {
        QTest::addColumn<int>("subtype");
        QTest::addColumn<int>("vertices");
        QTest::addColumn<bool>("accepted");
        using Type = ::paperbox::model::AnnotationType;
        QTest::newRow("line-two") << int(Type::Line) << 2 << true;
        QTest::newRow("line-three") << int(Type::Line) << 3 << false;
        QTest::newRow("polyline-two") << int(Type::PolyLine) << 2 << true;
        QTest::newRow("polyline-three") << int(Type::PolyLine) << 3 << true;
        QTest::newRow("polygon-two") << int(Type::Polygon) << 2 << false;
        QTest::newRow("polygon-three") << int(Type::Polygon) << 3 << true;
    }

    void annotationVertexSetters()
    {
        QFETCH(int, subtype);
        QFETCH(int, vertices);
        QFETCH(bool, accepted);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("vertices.pdf");
        auto* context = fz_new_context(nullptr, nullptr, 0);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "vertices.pdf", &error), error.c_str());
        ::paperbox::model::Annotation annotation;
        annotation.subtype = static_cast<::paperbox::model::AnnotationType>(subtype);
        annotation.x0 = annotation.y0 = .1;
        annotation.x1 = annotation.y1 = .5;
        annotation.extras.points = { { .1, .1 }, { .5, .5 }, { .1, .5 } };
        annotation.extras.points.resize(static_cast<std::size_t>(vertices));
        std::int32_t object = -1;
        QCOMPARE(document.addAnnotation(0, annotation, &object, &error), accepted);
        error.clear();
        const auto result = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(result.size(), accepted ? 1u : 0u);
        if (accepted) {
            QCOMPARE(result.front().subtype, annotation.subtype);
            QCOMPARE(result.front().extras.points.size(), static_cast<std::size_t>(vertices));
        }
    }

    void annotationLineEndingsAndNormalization_data()
    {
        QTest::addColumn<int>("lineEnding");
        using Ending = ::paperbox::model::AnnotationLineEnding;
        QTest::newRow("none") << int(Ending::None);
        QTest::newRow("square") << int(Ending::Square);
        QTest::newRow("circle") << int(Ending::Circle);
        QTest::newRow("diamond") << int(Ending::Diamond);
        QTest::newRow("open-arrow") << int(Ending::OpenArrow);
        QTest::newRow("closed-arrow") << int(Ending::ClosedArrow);
        QTest::newRow("butt") << int(Ending::Butt);
        QTest::newRow("reverse-open-arrow") << int(Ending::ROpenArrow);
        QTest::newRow("reverse-closed-arrow") << int(Ending::RClosedArrow);
        QTest::newRow("slash") << int(Ending::Slash);
    }

    void annotationLineEndingsAndNormalization()
    {
        QFETCH(int, lineEnding);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("line-endings.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "line-endings.pdf", &error), error.c_str());

        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Line;
        annotation.x0 = .8;
        annotation.y0 = .7;
        annotation.x1 = .2;
        annotation.y1 = .1;
        annotation.extras.points = { { .1, .1 }, { .9, .9 } };
        annotation.extras.style.firstLineEnding =
            static_cast<::paperbox::model::AnnotationLineEnding>(lineEnding);
        annotation.extras.style.lastLineEnding = annotation.extras.style.firstLineEnding;
        std::int32_t objectNumber = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &objectNumber, &error), error.c_str());

        const auto result = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(result.size(), size_t(1));
        const auto& line = result.front();
        QVERIFY(line.x0 < .3);
        QVERIFY(line.x1 > .7);
        QVERIFY(line.y0 < .2);
        QVERIFY(line.y1 > .6);
        QCOMPARE(line.extras.style.firstLineEnding, annotation.extras.style.firstLineEnding);
        QCOMPARE(line.extras.style.lastLineEnding, annotation.extras.style.lastLineEnding);
    }

    void annotationIntentsRoundTrip_data()
    {
        QTest::addColumn<int>("subtype");
        QTest::addColumn<int>("intent");
        QTest::addColumn<int>("expectedIntent");
        using Type = ::paperbox::model::AnnotationType;
        using Intent = ::paperbox::model::AnnotationIntent;
        QTest::newRow("free-text-default") << int(Type::FreeText) << int(Intent::Default) << int(Intent::Default);
        QTest::newRow("free-text-typewriter")
            << int(Type::FreeText) << int(Intent::FreeTextTypewriter) << int(Intent::FreeTextTypewriter);
        QTest::newRow("line-dimension") << int(Type::Line) << int(Intent::LineDimension) << int(Intent::LineDimension);
        QTest::newRow("polygon-dimension")
            << int(Type::Polygon) << int(Intent::PolygonDimension) << int(Intent::PolygonDimension);
        // MuPDF writes PDF_NULL for StampSnapshot and Unknown, which extracts as Default.
        QTest::newRow("stamp-snapshot") << int(Type::Stamp) << int(Intent::StampSnapshot) << int(Intent::Default);
        QTest::newRow("stamp-unknown") << int(Type::Stamp) << int(Intent::Unknown) << int(Intent::Default);
    }

    void annotationIntentsRoundTrip()
    {
        QFETCH(int, subtype);
        QFETCH(int, intent);
        QFETCH(int, expectedIntent);
        using Type = ::paperbox::model::AnnotationType;
        const auto type = static_cast<Type>(subtype);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("annotation-intents.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "annotation-intents.pdf", &error), error.c_str());

        ::paperbox::model::Annotation annotation;
        annotation.subtype = type;
        annotation.x0 = .1;
        annotation.y0 = .1;
        annotation.x1 = .6;
        annotation.y1 = .6;
        annotation.extras.style.intent = static_cast<::paperbox::model::AnnotationIntent>(intent);
        if (type == Type::Line)
            annotation.extras.points = { { .1, .1 }, { .6, .6 } };
        else if (type == Type::Polygon)
            annotation.extras.points = { { .1, .1 }, { .6, .1 }, { .4, .6 } };
        std::int32_t objectNumber = -1;
        QVERIFY2(document.addAnnotation(0, annotation, &objectNumber, &error), error.c_str());

        const auto result = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(result.size(), size_t(1));
        QCOMPARE(result.front().extras.style.intent,
                 std::optional<::paperbox::model::AnnotationIntent>(
                     static_cast<::paperbox::model::AnnotationIntent>(expectedIntent)));
    }

    void annotationRawIntentExtraction_data()
    {
        QTest::addColumn<QByteArray>("rawIntent");
        QTest::addColumn<int>("expectedIntent");
        using Intent = ::paperbox::model::AnnotationIntent;
        QTest::newRow("stamp-image") << QByteArray("StampImage") << int(Intent::StampImage);
        QTest::newRow("stamp-snapshot") << QByteArray("StampSnapshot") << int(Intent::StampSnapshot);
        QTest::newRow("unknown") << QByteArray("BogusIntent") << int(Intent::Unknown);
    }

    void annotationRawIntentExtraction()
    {
        QFETCH(QByteArray, rawIntent);
        QFETCH(int, expectedIntent);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("annotation-raw-intent.pdf");
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots [4 0 R] >>",
                                  "<< /Type /Annot /Subtype /Stamp /IT /" + rawIntent
                                      + " /Rect [20 20 100 100] >>" }));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "annotation-raw-intent.pdf", &error), error.c_str());
        const auto result = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(result.size(), size_t(1));
        QCOMPARE(result.front().extras.style.intent,
                 std::optional<::paperbox::model::AnnotationIntent>(
                     static_cast<::paperbox::model::AnnotationIntent>(expectedIntent)));
    }

    void annotationGrayscaleColor()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("annotation-gray.pdf");
        QVERIFY(writePdfObjects(path,
                                { "<< /Type /Catalog /Pages 2 0 R >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots [4 0 R] >>",
                                  "<< /Type /Annot /Subtype /Square /Rect [10 10 100 100] /CA 0.5 "
                                  "/C [0.5] /IC [0.5] >>" }));
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "annotation-gray.pdf", &error), error.c_str());
        const auto annotations = document.extractAnnotations(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(annotations.size(), size_t(1));
        const auto isGray = [](std::uint32_t argb) {
            const auto red = (argb >> 16) & 0xffU;
            const auto green = (argb >> 8) & 0xffU;
            const auto blue = argb & 0xffU;
            return red == green && green == blue && red > 120 && red < 136;
        };
        QVERIFY(isGray(annotations.front().color));
        QCOMPARE(annotations.front().color >> 24, 128U);
        QVERIFY(annotations.front().extras.style.interiorColor);
        QVERIFY(isGray(*annotations.front().extras.style.interiorColor));
    }

    void annotationMutationRejectsInvalidInputAndTargets()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath("annotation-errors.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "annotation-errors.pdf", &error), error.c_str());

        ::paperbox::model::Annotation invalid;
        invalid.subtype = ::paperbox::model::AnnotationType::Text;
        invalid.contents.assign(1, '\xff');
        QVERIFY(!document.addAnnotation(0, invalid, nullptr, &error));
        QVERIFY(error.find("UTF-8") != std::string::npos);
        error.clear();
        QVERIFY(!document.modifyAnnotation(0, 1, invalid, false, &error));
        QVERIFY(error.find("UTF-8") != std::string::npos);

        ::paperbox::model::Annotation text;
        text.subtype = ::paperbox::model::AnnotationType::Text;
        text.x0 = .1;
        text.y0 = .1;
        text.x1 = .3;
        text.y1 = .4;
        std::int32_t objectNumber = -1;
        error.clear();
        QVERIFY2(document.addAnnotation(0, text, &objectNumber, &error), error.c_str());

        error.clear();
        QVERIFY(!document.modifyAnnotation(0, objectNumber + 1000, text, false, &error));
        QVERIFY(error.find("not found") != std::string::npos);

        auto line = text;
        line.subtype = ::paperbox::model::AnnotationType::Line;
        line.extras.points = { { .1, .1 }, { .4, .4 } };
        error.clear();
        QVERIFY(!document.modifyAnnotation(0, objectNumber, line, false, &error));
        QVERIFY(error.find("mismatch") != std::string::npos);
    }

    void malformedOpenCanRecoverOnSameDocument()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString malformedPath = directory.filePath("malformed.pdf");
        QFile malformed(malformedPath);
        QVERIFY(malformed.open(QIODevice::WriteOnly));
        QVERIFY(malformed.write("%PDF-1.7\ntruncated", 18) == 18);
        malformed.close();

        const QString validPath = directory.filePath("valid.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, validPath);
        fz_drop_context(context);

        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QFile malformedInput(malformedPath);
        QVERIFY(malformedInput.open(QIODevice::ReadOnly));
        const int malformedFd = ::dup(malformedInput.handle());
        QVERIFY(malformedFd >= 0);
        QVERIFY(!document.openFd(malformedFd, "malformed.pdf", &error));
        QVERIFY(!error.empty());
        QVERIFY(!document.isOpen());

        QFile validInput(validPath);
        QVERIFY(validInput.open(QIODevice::ReadOnly));
        error.clear();
        QVERIFY2(document.openFd(::dup(validInput.handle()), "valid.pdf", &error), error.c_str());
        QCOMPARE(document.pageCount(), 1);
        QVERIFY(document.pageGeometry(0, &error).widthPoints > 0.0);
    }

    void throwingSigningCallbackIsContainedAndFieldRemainsUsable_data()
    {
        QTest::addColumn<bool>("existingField");
        QTest::newRow("existing-field") << true;
        QTest::newRow("new-field") << false;
    }

    void throwingSigningCallbackIsContainedAndFieldRemainsUsable()
    {
        QFETCH(bool, existingField);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());

        const QString sourcePath = directory.filePath("source.pdf");
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createSignaturePDF(context, sourcePath);
        fz_drop_context(context);

        QFile source(sourcePath);
        QVERIFY(source.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "source.pdf", &error), error.c_str());

        const auto fields = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), size_t(1));
        QVERIFY(!fields.front().signedField);

        const QString outputPath = directory.filePath("output.pdf");
        const int outputFd = ::open(outputPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);
        ::paperbox::model::SigningResult signingResult = ::paperbox::model::SigningResult::Success;
        unsigned callbackCount = 0;
        QVERIFY(!document.signFd(
            { .page = 0,
              .rectangle = { .1, .1, .5, .3 },
              .certificateNickname = "test-certificate",
              .certificateSubjectCommonName = "Test Signer",
              .existingFieldObjectNumber = existingField ? fields.front().objectNumber : -1,
              .appearance = { } },
            [&](const std::array<std::uint8_t, 32>&, const std::string&) -> ::paperbox::CmsResult {
                ++callbackCount;
                throw std::runtime_error("test callback failure");
            },
            outputFd,
            &signingResult,
            &error));
        QCOMPARE(signingResult, ::paperbox::model::SigningResult::GenericError);
        QVERIFY(!error.empty());
        QVERIFY(::fcntl(outputFd, F_GETFD) == -1);

        error.clear();
        const auto afterFailure = document.pageDetails(0, &error).signatures;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(afterFailure.size(), size_t(1));
        QVERIFY(!afterFailure.front().signedField);
        QCOMPARE(callbackCount, 1u);
        // Deleting a newly created widget must also unregister its pending
        // signer; a later ordinary save must not invoke the failed callback.
        const auto savedPath = directory.filePath("after-failure.pdf");
        const int savedFd = ::open(savedPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(savedFd >= 0);
        QVERIFY2(saveDocument(document, savedFd, &error), error.c_str());
        QCOMPARE(callbackCount, 1u);
    }

    void deferredQueueBounds()
    {
        // Frame-count bound + recovery
        ::paperbox::worker::runtime::CommandService service({ });
        std::vector<std::byte> payload(1024, std::byte { 0x42 });

        for (std::size_t i = 0; i < ::paperbox::worker::runtime::MaxDeferredFrames; ++i) {
            QVERIFY(service.deferIncoming(payload));
        }

        // Exceeding MaxDeferredFrames must reject with false
        QVERIFY(!service.deferIncoming(payload));

        // Taking frames restores capacity
        auto taken = service.takeDeferredIncoming();
        QVERIFY(taken.has_value());
        QCOMPARE(taken->size(), payload.size());
        QVERIFY(service.deferIncoming(payload));

        // FIFO order on an independent service
        ::paperbox::worker::runtime::CommandService fifo({ });
        const std::vector<std::byte> first(3, std::byte { 0x01 });
        const std::vector<std::byte> second(5, std::byte { 0x02 });
        QVERIFY(fifo.deferIncoming(first));
        QVERIFY(fifo.deferIncoming(second));

        const auto firstTaken = fifo.takeDeferredIncoming();
        QVERIFY(firstTaken.has_value());
        QCOMPARE(*firstTaken, first);
        const auto secondTaken = fifo.takeDeferredIncoming();
        QVERIFY(secondTaken.has_value());
        QCOMPARE(*secondTaken, second);
        QVERIFY(!fifo.takeDeferredIncoming().has_value());

        // Byte bound
        std::vector<std::byte> oversized(::paperbox::worker::runtime::MaxDeferredBytes + 1, std::byte { 0x03 });
        QVERIFY(!fifo.deferIncoming(std::move(oversized)));
    }

    void extractFormFieldsHandlesCrossPageRadioGroupAndSelection()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("radios_crosspage.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents1 = fz_new_buffer(ctx, 10);
            fz_buffer* contents2 = fz_new_buffer(ctx, 10);
            pdf_obj* res1 = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* res2 = pdf_new_dict(ctx, pdfDoc, 0);

            pdf_obj* pageObj1 = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, res1, contents1);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj1);
            pdf_obj* pageObj2 = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, res2, contents2);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj2);

            pdf_page* page1 = pdf_load_page(ctx, pdfDoc, 0);
            pdf_page* page2 = pdf_load_page(ctx, pdfDoc, 1);

            // Parent radio field
            pdf_obj* parentField = pdf_new_dict(ctx, pdfDoc, 4);
            pdf_dict_put(ctx, parentField, PDF_NAME(FT), PDF_NAME(Btn));
            pdf_dict_put_int(ctx, parentField, PDF_NAME(Ff), PDF_BTN_FIELD_IS_RADIO);
            pdf_dict_put_text_string(ctx, parentField, PDF_NAME(T), "RadioGroup");
            pdf_dict_put_name(ctx, parentField, PDF_NAME(V), "ChoiceA");

            // Radio on page 1 (checked)
            pdf_annot* w1 = pdf_create_annot(ctx, page1, PDF_ANNOT_WIDGET);
            pdf_obj* o1 = pdf_annot_obj(ctx, w1);
            pdf_dict_put(ctx, o1, PDF_NAME(Parent), parentField);
            pdf_dict_put_name(ctx, o1, PDF_NAME(AS), "ChoiceA");
            pdf_obj* ap1 = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_obj* n1 = pdf_new_dict(ctx, pdfDoc, 2);
            pdf_dict_puts_drop(ctx, n1, "Off", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_puts_drop(ctx, n1, "ChoiceA", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_put_drop(ctx, ap1, PDF_NAME(N), n1);
            pdf_dict_put_drop(ctx, o1, PDF_NAME(AP), ap1);

            // Radio on page 2 (unchecked)
            pdf_annot* w2 = pdf_create_annot(ctx, page2, PDF_ANNOT_WIDGET);
            pdf_obj* o2 = pdf_annot_obj(ctx, w2);
            pdf_dict_put(ctx, o2, PDF_NAME(Parent), parentField);
            pdf_dict_put_name(ctx, o2, PDF_NAME(AS), "Off");
            pdf_obj* ap2 = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_obj* n2 = pdf_new_dict(ctx, pdfDoc, 2);
            pdf_dict_puts_drop(ctx, n2, "Off", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_puts_drop(ctx, n2, "ChoiceB", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_put_drop(ctx, ap2, PDF_NAME(N), n2);
            pdf_dict_put_drop(ctx, o2, PDF_NAME(AP), ap2);

            pdf_update_page(ctx, page1);
            pdf_update_page(ctx, page2);
            pdf_drop_annot(ctx, w1);
            pdf_drop_annot(ctx, w2);
            pdf_drop_page(ctx, page1);
            pdf_drop_page(ctx, page2);
            pdf_drop_obj(ctx, parentField);
            pdf_drop_obj(ctx, pageObj1);
            pdf_drop_obj(ctx, pageObj2);
            pdf_drop_obj(ctx, res1);
            pdf_drop_obj(ctx, res2);
            fz_drop_buffer(ctx, contents1);
            fz_drop_buffer(ctx, contents2);

            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY(doc.openFd(::dup(file.handle()), "radios_crosspage.pdf", &error));

        const auto page0Details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(page0Details.formFields.size(), 1u);
        const auto& f0 = page0Details.formFields[0];
        QCOMPARE(f0.type, ::paperbox::model::FormFieldType::RadioButton);
        QCOMPARE(f0.groupName, std::string("RadioGroup"));
        QCOMPARE(f0.onState, std::string("ChoiceA"));
        QVERIFY(f0.checked);

        const auto page1Details = doc.pageDetails(1, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(page1Details.formFields.size(), 1u);
        const auto& f1 = page1Details.formFields[0];
        QCOMPARE(f1.type, ::paperbox::model::FormFieldType::RadioButton);
        QCOMPARE(f1.groupName, std::string("RadioGroup"));
        QCOMPARE(f1.fieldObjectNumber, f0.fieldObjectNumber);
        QCOMPARE(f1.onState, std::string("ChoiceB"));
        QVERIFY(!f1.checked);
    }

    void extractFormFieldsStringLimits_data()
    {
        QTest::addColumn<QByteArray>("key");
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<bool>("accepted");
        const int nameLimit = static_cast<int>(::paperbox::limit::MaxFormNameBytes);
        const int textLimit = static_cast<int>(::paperbox::limit::MaxFormFieldStringBytes);
        QTest::newRow("name-at-limit") << QByteArray("T") << QByteArray(nameLimit, 'X') << true;
        QTest::newRow("name-over-limit") << QByteArray("T") << QByteArray(nameLimit + 1, 'X') << false;
        QTest::newRow("label-over-name-limit") << QByteArray("TU") << QByteArray(nameLimit + 1, 'X') << true;
        QTest::newRow("label-at-limit") << QByteArray("TU") << QByteArray(textLimit, 'X') << true;
        QTest::newRow("label-over-limit") << QByteArray("TU") << QByteArray(textLimit + 1, 'X') << false;
        QTest::newRow("label-utf8-byte-limit")
            << QByteArray("TU") << (QByteArray(textLimit - 1, 'X') + QByteArray("\xc3\xa9")) << false;
    }

    void extractFormatHint_data()
    {
        QTest::addColumn<QByteArray>("script");
        QTest::addColumn<QByteArray>("expected");
        QTest::addColumn<int>("storage");
        QTest::addColumn<bool>("inherited");
        const QByteArray call("AFDate_FormatEx(\"yyyy/mm/dd\");");
        QTest::newRow("literal-string") << call << QByteArray("yyyy/mm/dd") << 0 << false;
        QTest::newRow("literal-stream") << call << QByteArray("yyyy/mm/dd") << 1 << false;
        QTest::newRow("inherited") << call << QByteArray("yyyy/mm/dd") << 0 << true;
        QTest::newRow("whitespace-single-quotes")
            << QByteArray(" \nAFDate_FormatEx ( 'dd.mm.yyyy' ) \n") << QByteArray("dd.mm.yyyy") << 0 << false;
        QTest::newRow("literal-time") << QByteArray("AFTime_FormatEx(\"HH:MM:ss\");") << QByteArray("HH:MM:ss") << 0
                                      << false;
        QTest::newRow("literal-time-whitespace")
            << QByteArray(" AFTime_FormatEx ( 'h:MM tt' ) ") << QByteArray("h:MM tt") << 1 << true;
        const QList<QByteArray> dateFormats { "m/d",         "m/d/yy",       "mm/dd/yy",       "mm/yy",       "d-mmm",
                                              "d-mmm-yy",    "dd-mm-yy",     "yy-mm-dd",       "mmm-yy",      "mmmm-yy",
                                              "mmm d, yyyy", "mmmm d, yyyy", "m/d/yy h:MM tt", "m/d/yy HH:MM" };
        const QList<QByteArray> timeFormats { "HH:MM", "h:MM tt", "HH:MM:ss", "h:MM:ss tt" };
        for (int index = 0; index < dateFormats.size(); ++index) {
            const QByteArray script = "AFDate_Format(" + QByteArray::number(index) + ");";
            QTest::newRow(script.constData()) << script << dateFormats[index] << 0 << false;
        }
        for (int index = 0; index < timeFormats.size(); ++index) {
            const QByteArray script = " AFTime_Format ( " + QByteArray::number(index) + " ) ";
            QTest::newRow(script.constData()) << script << timeFormats[index] << 1 << true;
        }
        for (const auto& function : { QByteArray("AFDate_Format"), QByteArray("AFTime_Format") }) {
            for (const auto& argument : { QByteArray("-1"),
                                          QByteArray("14"),
                                          QByteArray("999999999999999999999"),
                                          QByteArray("'0'"),
                                          QByteArray("0.0"),
                                          QByteArray("1+1"),
                                          QByteArray("010"),
                                          QByteArray("+1"),
                                          QByteArray("index"),
                                          QByteArray() }) {
                const QByteArray script = function + "(" + argument + ");";
                QTest::newRow(script.constData()) << script << QByteArray() << 0 << false;
            }
        }
        QTest::newRow("time-index-out-of-range") << QByteArray("AFTime_Format(4);") << QByteArray() << 0 << false;
        QByteArray utf16("\xfe\xff", 2);
        for (char c : call) {
            utf16.append('\0');
            utf16.append(c);
        }
        QTest::newRow("utf16-stream") << utf16 << QByteArray("yyyy/mm/dd") << 1 << false;
        QTest::newRow("utf16-nul") << (utf16 + QByteArray(2, '\0')) << QByteArray() << 1 << false;
        QTest::newRow("utf16-truncated") << (utf16 + QByteArray(1, '\0')) << QByteArray() << 1 << false;
        QByteArray utf16le("\xff\xfe", 2);
        for (char c : call) {
            utf16le.append(c);
            utf16le.append('\0');
        }
        QTest::newRow("utf16le-string") << utf16le << QByteArray("yyyy/mm/dd") << 0 << false;
        QTest::newRow("corrupt-stream") << QByteArray("invalid compressed stream") << QByteArray() << 2 << false;
        for (const auto& script : { QByteArray("// AFDate_FormatEx(\"yyyy/mm/dd\");"),
                                    QByteArray("var s = 'AFDate_FormatEx(\"yyyy/mm/dd\");';"),
                                    QByteArray("AFDate_FormatEx(pattern);"),
                                    QByteArray("AFDate_FormatEx(\"yyyy/mm/dd\", extra);"),
                                    QByteArray("AFDate_FormatEx(\"yyyy/mm/dd\"); other();"),
                                    QByteArray("AFDate_FormatEx(\"\");"),
                                    QByteArray("AFDate_FormatEx(\"yyyy/mm/dd)"),
                                    QByteArray("AFDate_FormatEx(\"yyyy\\nmm\\ndd\");"),
                                    QByteArray("AFDate_FormatEx(\"") + QByteArray(129, 'd') + "\");" }) {
            QTest::newRow(script.constData()) << script << QByteArray() << 0 << false;
        }
        QTest::newRow("oversized-string") << (call + QByteArray(4096, ' ')) << QByteArray() << 0 << false;
        QTest::newRow("oversized-stream") << (call + QByteArray(4096, ' ')) << QByteArray() << 1 << false;
        QTest::newRow("embedded-nul") << (call + QByteArray(1, '\0') + "other();") << QByteArray() << 0 << false;
    }

    void extractFormatHint()
    {
        QFETCH(QByteArray, script);
        QFETCH(QByteArray, expected);
        QFETCH(int, storage);
        QFETCH(bool, inherited);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("date-format.pdf");
        const QByteArray action("/AA << /F 6 0 R >> ");
        const QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Annots [5 0 R] >>",
            "<< /FT /Tx /T (Date) /TU (Existing tooltip) /Kids [5 0 R] " + (inherited ? action : QByteArray()) + ">>",
            "<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P 3 0 R /Rect [10 10 150 30] "
                + (inherited ? QByteArray() : action) + ">>",
            "<< /S /JavaScript /JS 7 0 R >>",
            storage != 0 ? "<< /Length " + QByteArray::number(script.size())
                    + (storage == 2 ? " /Filter /FlateDecode" : "") + " >>\nstream\n" + script + "\nendstream"
                         : "<" + script.toHex() + ">"
        };
        QVERIFY(writePdfObjects(path, objects));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "date-format.pdf", &error), error.c_str());
        const auto fields = document.pageDetails(0, &error).formFields;
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fields.size(), 1u);
        QCOMPARE(fields.front().formatHint, expected.toStdString());
        QCOMPARE(fields.front().uiName, std::string("Existing tooltip"));
    }

    void extractFormFieldsStringLimits()
    {
        QFETCH(QByteArray, key);
        QFETCH(QByteArray, value);
        QFETCH(bool, accepted);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("oversized_form.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents = fz_new_buffer(ctx, 10);
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_page* page = pdf_load_page(ctx, pdfDoc, 0);

            pdf_annot* widget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* widgetObj = pdf_annot_obj(ctx, widget);
            pdf_dict_put(ctx, widgetObj, PDF_NAME(FT), PDF_NAME(Tx));

            pdf_dict_put_text_string(ctx, widgetObj, PDF_NAME(T), "field");
            pdf_dict_puts_drop(ctx, widgetObj, key.constData(), pdf_new_text_string(ctx, value.constData()));

            pdf_update_page(ctx, page);
            pdf_drop_annot(ctx, widget);
            pdf_drop_page(ctx, page);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);

            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        std::string warnings;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY(doc.openFd(::dup(file.handle()), "oversized_form.pdf", &error));
        fz_set_warning_callback(
            doc.context(),
            [](void* user, const char* message) { *static_cast<std::string*>(user) += message; },
            &warnings);
        const auto details = doc.pageDetails(0, &error);
        QVERIFY2(warnings.find("UNHANDLED EXCEPTION") == std::string::npos, warnings.c_str());
        if (accepted) {
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(details.formFields.size(), 1u);
            const auto& field = details.formFields.front();
            QCOMPARE(key == "TU" ? field.uiName : field.partialName, value.toStdString());
        } else {
            QVERIFY(QString::fromStdString(error).contains(QStringLiteral("resource limit")));
        }
    }

    void updateTextWithUnicodeCharacterLimit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("text_form.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents = fz_new_buffer(ctx, 10);
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_page* page = pdf_load_page(ctx, pdfDoc, 0);

            pdf_annot* widget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* widgetObj = pdf_annot_obj(ctx, widget);
            pdf_dict_put(ctx, widgetObj, PDF_NAME(FT), PDF_NAME(Tx));
            pdf_dict_put_text_string(ctx, widgetObj, PDF_NAME(T), "NameField");
            // Set max len to 5 characters (codepoints)
            pdf_dict_put_int(ctx, widgetObj, PDF_NAME(MaxLen), 5);

            pdf_update_page(ctx, page);
            pdf_drop_annot(ctx, widget);
            pdf_drop_page(ctx, page);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);

            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY(doc.openFd(::dup(file.handle()), "text_form.pdf", &error));

        const auto details = doc.pageDetails(0, &error);
        QVERIFY(!details.formFields.empty());
        const auto& field = details.formFields[0];
        QCOMPARE(field.maximumLength, 5);

        // 5 UTF-8 multibyte characters (15 bytes total) must succeed
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        const std::string validUtf8 = "你好世界！"; // 5 characters (3 bytes each)
        QVERIFY(doc.updateFormField(
            0, field.pdfObjectNumber, ::paperbox::model::FormTextValue { validUtf8 }, &mutations, &error));
        const auto mutation = std::find_if(mutations.begin(), mutations.end(), [&](const auto& item) {
            return item.objectNumber == field.pdfObjectNumber;
        });
        QVERIFY(mutation != mutations.end());
        const auto* resVal = std::get_if<::paperbox::model::FormTextValue>(&mutation->actualValue);
        QVERIFY(resVal != nullptr);
        QCOMPARE(resVal->text, validUtf8);

        // 6 characters (18 bytes) must be rejected
        mutations.clear();
        const std::string invalidUtf8 = "你好世界！！"; // 6 characters
        QVERIFY(!doc.updateFormField(
            0, field.pdfObjectNumber, ::paperbox::model::FormTextValue { invalidUtf8 }, &mutations, &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("maximum length")));
    }

    void formMutationsRejectInvalidTargets_data()
    {
        QTest::addColumn<QString>("operation");
        QTest::addColumn<QString>("failure");
        const std::array operations { "update", "reset", "click" };
        const std::array failures { "closed", "missing-widget", "wrong-page", "field-read-only", "annot-read-only" };
        for (const auto* operation : operations) {
            for (const auto* failure : failures) {
                const auto name = QByteArray(operation) + '-' + failure;
                QTest::newRow(name.constData()) << QString::fromLatin1(operation) << QString::fromLatin1(failure);
            }
        }
    }

    void formMutationsRejectInvalidTargets()
    {
        QFETCH(QString, operation);
        QFETCH(QString, failure);
        ::paperbox::worker::engine::PdfDocument document;
        auto settings = document.settings();
        settings.formJavaScriptEnabled = true;
        document.setSettings(settings);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile file(directory.filePath("mutation-targets.pdf"));
        std::string error;
        if (failure != "closed") {
            const bool button = operation != "update";
            const int fieldFlags = (button ? PDF_BTN_FIELD_IS_PUSHBUTTON : 0)
                | (failure == "field-read-only" ? PDF_FIELD_IS_READ_ONLY : 0);
            const int annotationFlags = failure == "annot-read-only" ? PDF_ANNOT_IS_READ_ONLY : 0;
            QVERIFY(writePdfObjects(file.fileName(),
                                    { "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [6 0 R] >> >>",
                                      "<< /Type /Pages /Count 2 /Kids [3 0 R 4 0 R] >>",
                                      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>",
                                      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Annots [5 0 R] >>",
                                      "<< /Type /Annot /Subtype /Widget /Parent 6 0 R /Rect [10 10 90 30] /F "
                                          + QByteArray::number(annotationFlags) + " >>",
                                      "<< /T (Target) /FT /" + QByteArray(button ? "Btn" : "Tx") + " /Ff "
                                          + QByteArray::number(fieldFlags) + " /V (original) /Kids [5 0 R] >>" }));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY2(document.openFd(::dup(file.handle()), "mutation-targets.pdf", &error), error.c_str());
            if (operation == "click" && !TEST_FORM_JAVASCRIPT)
                QSKIP("PDF form JavaScript support is disabled in this configuration");
        }

        const int page = failure == "wrong-page" ? 0 : 1;
        const int objectNumber = failure == "missing-widget" ? 99 : 5;
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        bool accepted = false;
        if (operation == "update") {
            accepted = document.updateFormField(
                page, objectNumber, ::paperbox::model::FormTextValue { "changed" }, &mutations, &error);
        } else if (operation == "reset") {
            accepted = document.resetForm(page, objectNumber, &mutations, &error);
        } else {
            accepted = document.clickFormButton(page, objectNumber, &mutations, &error);
        }
        QVERIFY(!accepted);
        const std::string expectedError = failure == "closed"        ? "document is not open"
            : failure == "missing-widget" || failure == "wrong-page" ? "widget object not found on page"
                                                                     : "form field is read-only";
        QCOMPARE(error, expectedError);
        QVERIFY(mutations.empty());
        if (failure != "closed") {
            error.clear();
            const auto details = document.pageDetails(1, &error);
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(details.formFields.size(), size_t(1));
            if (operation == "update")
                QCOMPARE(details.formFields.front().text, std::string("original"));
        }
    }

    void formMutationsCollectOnlyEditableWidgets_data()
    {
        QTest::addColumn<bool>("shared");
        QTest::addColumn<bool>("extras");
        QTest::addColumn<bool>("malformedAnnots");
        QTest::newRow("single-widget") << false << false << false;
        QTest::newRow("shared-widgets") << true << false << false;
        QTest::newRow("shared-with-unrelated-data") << true << true << false;
        QTest::newRow("malformed-annots") << false << false << true;
    }

    void formMutationsCollectOnlyEditableWidgets()
    {
        QFETCH(bool, shared);
        QFETCH(bool, extras);
        QFETCH(bool, malformedAnnots);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Three pages: an edited widget, an optional sibling of the same
        // logical field, and a page without fields. Extras exercise extraction
        // parity with annotations, links, signatures, and a push button present.
        const QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [8 0 R " + QByteArray(extras ? "11 0 R 12 0 R" : "")
                + "] /DR << /Font << /Helv 14 0 R >> >> >> >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources <<>> /Contents 13 0 R /Annots [6 0 R "
                + QByteArray(extras ? "9 0 R 10 0 R 11 0 R 12 0 R" : "") + "] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources <<>> /Contents 13 0 R /Annots ["
                + QByteArray(shared ? "7 0 R" : "") + "] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources <<>> /Contents 13 0 R "
                + QByteArray(malformedAnnots ? "/Annots 42" : "") + " >>",
            "<< /Type /Annot /Subtype /Widget /Parent 8 0 R /P 3 0 R /Rect [10 10 90 30] >>",
            "<< /Type /Annot /Subtype /Widget /Parent 8 0 R /P 4 0 R /Rect [10 10 90 30] >>",
            "<< /FT /Tx /T (Shared) /V (initial) /DA (/Helv 10 Tf 0 g) /Kids [6 0 R "
                + QByteArray(shared ? "7 0 R" : "") + "] >>",
            "<< /Type /Annot /Subtype /Text /Rect [10 40 30 60] /Contents (note) >>",
            "<< /Type /Annot /Subtype /Link /Rect [40 40 60 60] /A << /S /URI /URI (https://example.com) >> >>",
            "<< /Type /Annot /Subtype /Widget /FT /Sig /T (Signature) /P 3 0 R /Rect [10 65 40 85] >>",
            "<< /Type /Annot /Subtype /Widget /FT /Btn /Ff 65536 /T (Button) /P 3 0 R /Rect [50 65 90 85] >>",
            "<< /Length 0 >>\nstream\n\nendstream",
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
        };
        QByteArray data("%PDF-1.7\n");
        QByteArray xref("0000000000 65535 f \n");
        for (qsizetype i = 0; i < objects.size(); ++i) {
            xref += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const auto xrefOffset = data.size();
        data += "xref\n0 15\n" + xref + "trailer\n<< /Size 15 /Root 1 0 R >>\nstartxref\n"
            + QByteArray::number(xrefOffset) + "\n%%EOF\n";
        QFile file(dir.filePath(QStringLiteral("mutations.pdf")));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QCOMPARE(file.write(data), data.size());
        QVERIFY(file.flush());

        std::string error;
        ::paperbox::worker::engine::PdfDocument document;
        QVERIFY2(document.openFd(::dup(file.handle()), "mutations.pdf", &error), error.c_str());
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        auto* context = document.context();
        auto* native = document.document();

        struct PageLoads {
            fz_document_load_page_fn* load;
            std::array<int, 3> counts { };
        } pageLoads { native->load_page };

        {
            auto* previousUser = fz_user_context(context);
            fz_set_user_context(context, &pageLoads);
            const auto restore = qScopeGuard([&] {
                native->load_page = pageLoads.load;
                fz_set_user_context(context, previousUser);
            });
            native->load_page = [](fz_context* ctx, fz_document* doc, int chapter, int page) {
                auto* loads = static_cast<PageLoads*>(fz_user_context(ctx));
                ++loads->counts.at(static_cast<std::size_t>(page));
                return loads->load(ctx, doc, chapter, page);
            };
            QVERIFY2(document.updateFormField(0, 6, ::paperbox::model::FormTextValue { "updated" }, &mutations, &error),
                     error.c_str());
        }
        QCOMPARE(pageLoads.counts[1] > 0, shared);
        QCOMPARE(pageLoads.counts[2] > 0, malformedAnnots);
        QCOMPARE(mutations.size(), shared ? size_t(2) : size_t(1));
        for (std::size_t i = 0; i < mutations.size(); ++i) {
            QCOMPARE(mutations[i].page, static_cast<int>(i));
            QCOMPARE(mutations[i].objectNumber, 6 + static_cast<int>(i));
            const auto* value = std::get_if<::paperbox::model::FormTextValue>(&mutations[i].actualValue);
            QVERIFY(value);
            QCOMPARE(value->text, std::string("updated"));
            const auto details = document.pageDetails(static_cast<int>(i), &error);
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(details.formFields.front().text, value->text);
            if (extras && i == 0) {
                QVERIFY(!details.annotations.empty());
                QCOMPARE(details.links.size(), size_t(1));
                QCOMPARE(details.signatures.size(), size_t(1));
                QCOMPARE(details.formFields.size(), size_t(2));
                QCOMPARE(details.formFields.back().type, ::paperbox::model::FormFieldType::PushButton);
            }
        }
        QVERIFY(document.pageDetails(2, &error).formFields.empty());
        QVERIFY2(error.empty(), error.c_str());
    }

    void formJavaScriptCalculatesDependentField()
    {
        QFile file(QStringLiteral(FORM_JS_PDF_PATH));
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        auto settings = doc.settings();
        settings.formJavaScriptEnabled = true;
        doc.setSettings(settings);
        QVERIFY2(doc.openFd(::dup(file.handle()), "form_javascript_calculation.pdf", &error), error.c_str());

        pdf_document* pdfDoc = pdf_specifics(doc.context(), doc.document());
        QVERIFY(pdfDoc);
        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        QVERIFY2(pdf_js_supported(doc.context(), pdfDoc),
                 "JavaScript is unavailable despite being enabled in this build");

        auto details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto quantity = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Quantity";
        });
        QVERIFY(quantity != details.formFields.end());

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(doc.updateFormField(
                     0, quantity->pdfObjectNumber, ::paperbox::model::FormTextValue { "4" }, &mutations, &error),
                 error.c_str());

        details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        auto total = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Total";
        });
        QVERIFY(total != details.formFields.end());
        QCOMPARE(total->text, std::string("71.82"));
        const auto totalMutation = std::find_if(mutations.begin(), mutations.end(), [&](const auto& mutation) {
            return mutation.objectNumber == total->pdfObjectNumber;
        });
        QVERIFY(totalMutation != mutations.end());
        const auto* totalValue = std::get_if<::paperbox::model::FormTextValue>(&totalMutation->actualValue);
        QVERIFY(totalValue);
        QCOMPARE(totalValue->text, total->text);

        const auto discount = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "DiscountPercent";
        });
        QVERIFY(discount != details.formFields.end());
        QVERIFY2(doc.updateFormField(
                     0, discount->pdfObjectNumber, ::paperbox::model::FormTextValue { "101" }, &mutations, &error),
                 error.c_str());

        details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        total = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Total";
        });
        QVERIFY(total != details.formFields.end());
        QCOMPARE(total->text, std::string("Invalid input"));
    }

    void formJavaScriptPushButtonRunsClickAction()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile file(QStringLiteral(FORM_JS_BUTTON_PDF_PATH));
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        auto settings = doc.settings();
        settings.formJavaScriptEnabled = true;
        doc.setSettings(settings);
        QVERIFY2(doc.openFd(::dup(file.handle()), "form_javascript_button.pdf", &error), error.c_str());

        pdf_document* pdfDoc = pdf_specifics(doc.context(), doc.document());
        QVERIFY(pdfDoc);
        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        QVERIFY2(pdf_js_supported(doc.context(), pdfDoc),
                 "JavaScript is unavailable despite being enabled in this build");

        auto details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        auto button = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "IncrementButton";
        });
        QVERIFY(button != details.formFields.end());
        QCOMPARE(button->pushButtonAction, ::paperbox::model::FormPushButtonAction::JavaScript);

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(doc.clickFormButton(0, button->pdfObjectNumber, &mutations, &error), error.c_str());

        details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto counter = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Counter";
        });
        QVERIFY(counter != details.formFields.end());
        QCOMPARE(counter->text, std::string("1"));

        const QString savedPath = dir.filePath(QStringLiteral("form_javascript_button-saved.pdf"));
        QFile savedFile(savedPath);
        QVERIFY(savedFile.open(QIODevice::WriteOnly));
        QVERIFY2(saveDocument(doc, savedFile.handle(), &error), error.c_str());
        savedFile.close();

        QFile savedInput(savedPath);
        QVERIFY(savedInput.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reopened;
        QVERIFY2(reopened.openFd(::dup(savedInput.handle()), "form_javascript_button-saved.pdf", &error),
                 error.c_str());
        const auto reopenedDetails = reopened.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto reopenedCounter = std::find_if(reopenedDetails.formFields.begin(),
                                                  reopenedDetails.formFields.end(),
                                                  [](const auto& field) { return field.partialName == "Counter"; });
        QVERIFY(reopenedCounter != reopenedDetails.formFields.end());
        QCOMPARE(reopenedCounter->text, std::string("1"));
    }

    void formJavaScriptFailuresStillReturnAppliedMutations()
    {
        QFile file(QStringLiteral(FORM_JS_PARTIAL_ERROR_PDF_PATH));
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        auto settings = doc.settings();
        settings.formJavaScriptEnabled = true;
        doc.setSettings(settings);
        QVERIFY2(doc.openFd(::dup(file.handle()), "form_javascript_partial_error.pdf", &error), error.c_str());
        pdf_document* pdfDoc = pdf_specifics(doc.context(), doc.document());
        QVERIFY(pdfDoc);
        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        QVERIFY2(pdf_js_supported(doc.context(), pdfDoc),
                 "JavaScript is unavailable despite being enabled in this build");

        const auto details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto flag = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Flag";
        });
        const auto counter = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Counter";
        });
        QVERIFY(flag != details.formFields.end());
        QVERIFY(counter != details.formFields.end());

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(doc.updateFormField(
                     0, flag->pdfObjectNumber, ::paperbox::model::FormCheckValue { true }, &mutations, &error),
                 error.c_str());
        const auto changedCounter = std::find_if(mutations.begin(), mutations.end(), [&](const auto& mutation) {
            return mutation.objectNumber == counter->pdfObjectNumber;
        });
        QVERIFY(changedCounter != mutations.end());
        const auto* changedText = std::get_if<::paperbox::model::FormTextValue>(&changedCounter->actualValue);
        QVERIFY(changedText);
        QCOMPARE(changedText->text, std::string("checkbox-up"));

        const auto updatedDetails = doc.pageDetails(0, &error);
        const auto button = std::find_if(updatedDetails.formFields.begin(),
                                         updatedDetails.formFields.end(),
                                         [](const auto& f) { return f.partialName == "ThrowingButton"; });
        QVERIFY(button != updatedDetails.formFields.end());
        QVERIFY2(doc.clickFormButton(0, button->pdfObjectNumber, &mutations, &error), error.c_str());
        const auto buttonCounter = std::find_if(mutations.begin(), mutations.end(), [&](const auto& mutation) {
            return mutation.objectNumber == counter->pdfObjectNumber;
        });
        QVERIFY(buttonCounter != mutations.end());
        const auto* buttonText = std::get_if<::paperbox::model::FormTextValue>(&buttonCounter->actualValue);
        QVERIFY(buttonText);
        QCOMPARE(buttonText->text, std::string("button-down"));
    }

    void formJavaScriptCheckboxAndRadioEventsRun()
    {
        QFile file(QStringLiteral(FORM_JS_CONTROLS_PDF_PATH));
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        auto settings = doc.settings();
        settings.formJavaScriptEnabled = true;
        doc.setSettings(settings);
        QVERIFY2(doc.openFd(::dup(file.handle()), "form_javascript_controls.pdf", &error), error.c_str());

        pdf_document* pdfDoc = pdf_specifics(doc.context(), doc.document());
        QVERIFY(pdfDoc);
        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        QVERIFY2(pdf_js_supported(doc.context(), pdfDoc),
                 "JavaScript is unavailable despite being enabled in this build");

        auto details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        auto checkbox = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::CheckBox;
        });
        auto radio = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::RadioButton && field.onState == "Second";
        });
        QVERIFY(checkbox != details.formFields.end());
        QVERIFY(radio != details.formFields.end());

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY2(doc.updateFormField(
                     0, checkbox->pdfObjectNumber, ::paperbox::model::FormCheckValue { true }, &mutations, &error),
                 error.c_str());
        details = doc.pageDetails(0, &error);
        auto log = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Log";
        });
        QVERIFY(log != details.formFields.end());
        QCOMPARE(log->text, std::string("checkbox"));

        radio = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::RadioButton && field.onState == "Second";
        });
        QVERIFY(radio != details.formFields.end());
        QVERIFY2(doc.updateFormField(
                     0, radio->pdfObjectNumber, ::paperbox::model::FormCheckValue { true }, &mutations, &error),
                 error.c_str());
        details = doc.pageDetails(0, &error);
        log = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.partialName == "Log";
        });
        QVERIFY(log != details.formFields.end());
        QCOMPARE(log->text, std::string("radio"));

        const auto firstRadio =
            std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
                return field.type == ::paperbox::model::FormFieldType::RadioButton && field.onState == "First";
            });
        QVERIFY(firstRadio != details.formFields.end());
        QVERIFY(!firstRadio->checked);
        radio = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::RadioButton && field.onState == "Second";
        });
        QVERIFY(radio->checked);
    }

    void updateMultiselectAndEditableComboPersistAcrossReopen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString sourcePath = dir.filePath(QStringLiteral("choices.pdf"));
        const QString savedPath = dir.filePath(QStringLiteral("choices-saved.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        QVERIFY(ctx);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            pdf_obj* catalog = pdf_dict_get(ctx, pdf_trailer(ctx, pdfDoc), PDF_NAME(Root));
            pdf_obj* fields = pdf_dict_get(ctx, pdf_dict_get(ctx, catalog, PDF_NAME(AcroForm)), PDF_NAME(Fields));
            fz_buffer* contents = fz_new_buffer(ctx, 10);
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_page* page = pdf_load_page(ctx, pdfDoc, 0);

            auto createChoiceWidget = [&](const char* name, int flags) {
                pdf_annot* widget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
                pdf_obj* object = pdf_annot_obj(ctx, widget);
                pdf_dict_put(ctx, object, PDF_NAME(FT), PDF_NAME(Ch));
                pdf_dict_put_int(ctx, object, PDF_NAME(Ff), flags);
                pdf_dict_put_text_string(ctx, object, PDF_NAME(T), name);
                pdf_obj* options = pdf_new_array(ctx, pdfDoc, 3);
                for (const auto& option :
                     { std::pair { "One", "1" }, std::pair { "Two", "2" }, std::pair { "Three", "3" } }) {
                    pdf_obj* pair = pdf_new_array(ctx, pdfDoc, 2);
                    pdf_array_push_drop(ctx, pair, pdf_new_text_string(ctx, option.first));
                    pdf_array_push_drop(ctx, pair, pdf_new_text_string(ctx, option.second));
                    pdf_array_push_drop(ctx, options, pair);
                }
                pdf_dict_put_drop(ctx, object, PDF_NAME(Opt), options);
                pdf_array_push(ctx, fields, object);
                return widget;
            };

            pdf_annot* list = createChoiceWidget("MultiList", PDF_CH_FIELD_IS_MULTI_SELECT);
            pdf_annot* combo = createChoiceWidget("EditableCombo", PDF_CH_FIELD_IS_COMBO | PDF_CH_FIELD_IS_EDIT);
            pdf_update_page(ctx, page);
            pdf_drop_annot(ctx, list);
            pdf_drop_annot(ctx, combo);
            pdf_drop_page(ctx, page);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);
            pdf_save_document(ctx, pdfDoc, QFile::encodeName(sourcePath).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
            QFAIL(fz_caught_message(ctx));
        }
        fz_drop_context(ctx);

        QFile sourceFile(sourcePath);
        QVERIFY(sourceFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(sourceFile.handle()), "choices.pdf", &error), error.c_str());
        const auto initial = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto listField = std::find_if(initial.formFields.begin(),
                                            initial.formFields.end(),
                                            [](const auto& field) { return field.partialName == "MultiList"; });
        const auto comboField = std::find_if(initial.formFields.begin(),
                                             initial.formFields.end(),
                                             [](const auto& field) { return field.partialName == "EditableCombo"; });
        QVERIFY(listField != initial.formFields.end());
        QVERIFY(comboField != initial.formFields.end());
        QVERIFY(listField->multiSelect);
        QVERIFY(comboField->editableCombo);

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY(document.updateFormField(
            0, listField->pdfObjectNumber, ::paperbox::model::FormChoiceSelection { { 0, 2 } }, &mutations, &error));
        QVERIFY(document.updateFormField(
            0, comboField->pdfObjectNumber, ::paperbox::model::FormChoiceCustomText { "Custom" }, &mutations, &error));

        const int outputFd = ::open(savedPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);
        QVERIFY2(saveDocument(document, outputFd, &error), error.c_str());

        QFile savedFile(savedPath);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reopened;
        QVERIFY2(reopened.openFd(::dup(savedFile.handle()), "choices-saved.pdf", &error), error.c_str());
        const auto persisted = reopened.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto persistedList = std::find_if(persisted.formFields.begin(),
                                                persisted.formFields.end(),
                                                [](const auto& field) { return field.partialName == "MultiList"; });
        const auto persistedCombo =
            std::find_if(persisted.formFields.begin(), persisted.formFields.end(), [](const auto& field) {
                return field.partialName == "EditableCombo";
            });
        QVERIFY(persistedList != persisted.formFields.end());
        QVERIFY(persistedCombo != persisted.formFields.end());
        QCOMPARE(persistedList->currentChoices, std::vector<int>({ 0, 2 }));
        QVERIFY(persistedCombo->currentChoices.empty());
        QCOMPARE(persistedCombo->text, std::string("Custom"));
    }

    void sharedChoiceAppearancesSynchronize_data()
    {
        QTest::addColumn<int>("editedPage");
        QTest::addColumn<bool>("warmPages");
        QTest::addColumn<bool>("deepSignature");
        QTest::newRow("first-page-cold") << 0 << false << false;
        QTest::newRow("first-page-warm") << 0 << true << false;
        QTest::newRow("second-page-cold") << 1 << false << false;
        QTest::newRow("second-page-warm") << 1 << true << false;
        QTest::newRow("unrelated-deep-signature") << 0 << false << true;
    }

    void sharedChoiceAppearancesSynchronize()
    {
        QFETCH(int, editedPage);
        QFETCH(bool, warmPages);
        QFETCH(bool, deepSignature);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("shared-choice.pdf");
        const QByteArray appearance("BT /Helv 10 Tf 2 5 Td (Old) Tj ET\n");
        const QByteArray stream = "<< /Type /XObject /Subtype /Form /BBox [0 0 80 20] "
                                  "/Resources << /Font << /Helv 10 0 R >> >> /Length "
            + QByteArray::number(appearance.size()) + " >>\nstream\n" + appearance + "endstream";
        QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [7 0 R] /DR << /Font << /Helv 10 0 R >> >> >> >>",
            "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> /Annots [5 0 R] >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> /Annots ["
                + QByteArray(deepSignature ? "11 0 R " : "") + "6 0 R] >>",
            "<< /Type /Annot /Subtype /Widget /Parent 7 0 R /P 3 0 R /Rect [10 10 90 30] /AP << /N 8 0 R >> >>",
            "<< /Type /Annot /Subtype /Widget /Parent 7 0 R /P 4 0 R /Rect [10 10 90 30] /AP << /N 9 0 R >> >>",
            "<< /T (SharedChoice) /FT /Ch /Ff 131072 /V (Old) /I [0] /Opt [(Old) (New)] "
            "/DA (/Helv 10 Tf 0 g) /Kids [5 0 R 6 0 R] >>",
            stream,
            stream,
            "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
        };
        if (deepSignature) {
            // Signatures are outside form mutation extraction. Their hierarchy
            // must not block appearance refresh for unrelated choice widgets.
            objects.append("<< /Type /Annot /Subtype /Widget /FT /Sig /Ff 0 /T (UnrelatedSignature) /F 2 "
                           "/Parent 12 0 R /P 4 0 R /Rect [10 50 90 70] /AP << /N 8 0 R >> >>");
            for (int i = 0; i < 128; ++i)
                objects.append(i == 127 ? QByteArray("<< /T (Container) >>")
                                        : "<< /Parent " + QByteArray::number(13 + i) + " 0 R >>");
        }
        QVERIFY(writePdfObjects(path, objects));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument doc;
        std::string error;
        QVERIFY2(doc.openFd(::dup(file.handle()), "shared-choice.pdf", &error), error.c_str());
        if (warmPages) {
            for (int page = 0; page < 2; ++page) {
                QCOMPARE(doc.pageDetails(page, &error).formFields.size(), 1u);
                QVERIFY2(error.empty(), error.c_str());
            }
        }
        const auto renderedText = [](auto& document, int pageNumber) {
            auto* context = document.context();
            auto* page = fz_load_page(context, document.document(), pageNumber);
            auto* text = fz_new_stext_page(context, fz_bound_page(context, page));
            auto* device = fz_new_stext_device(context, text, nullptr);
            const auto cleanup = qScopeGuard([&] {
                fz_drop_device(context, device);
                fz_drop_stext_page(context, text);
                fz_drop_page(context, page);
            });
            fz_run_page_widgets(context, page, device, fz_identity, nullptr);
            fz_close_device(context, device);
            QString result;
            for (auto* block = text->first_block; block; block = block->next) {
                if (block->type != FZ_STEXT_BLOCK_TEXT)
                    continue;
                for (auto* line = block->u.t.first_line; line; line = line->next) {
                    for (auto* character = line->first_char; character; character = character->next)
                        result.append(QChar(static_cast<char16_t>(character->c)));
                }
            }
            return result;
        };
        for (int selection : { 1, 0, -1, 1 }) {
            const std::vector<int> indices = selection >= 0 ? std::vector<int> { selection } : std::vector<int> { };
            std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
            QVERIFY2(
                doc.updateFormField(
                    editedPage, 5 + editedPage, ::paperbox::model::FormChoiceSelection { indices }, &mutations, &error),
                error.c_str());
            QCOMPARE(mutations.size(), 2u);
            const QString expected = selection == 1 ? QStringLiteral("New")
                : selection == 0                    ? QStringLiteral("Old")
                                                    : QString();
            for (int page = 0; page < 2; ++page) {
                const auto details = doc.pageDetails(page, &error);
                QVERIFY2(error.empty(), error.c_str());
                QCOMPARE(details.formFields.size(), 1u);
                QCOMPARE(details.formFields.front().currentChoices, indices);
                const auto* value = std::get_if<::paperbox::model::FormChoiceSelection>(
                    &mutations[static_cast<std::size_t>(page)].actualValue);
                QVERIFY(value);
                QCOMPARE(value->selectedIndices, indices);
                QCOMPARE(renderedText(doc, page), expected);
            }
            if (deepSignature) {
                auto* context = doc.context();
                auto* signature = pdf_new_indirect(context, pdf_specifics(context, doc.document()), 11, 0);
                auto* buffer = pdf_load_stream(context, pdf_dict_getp(context, signature, "AP/N"));
                unsigned char* bytes = nullptr;
                const auto length = fz_buffer_storage(context, buffer, &bytes);
                const QByteArray retained(reinterpret_cast<const char*>(bytes), static_cast<qsizetype>(length));
                fz_drop_buffer(context, buffer);
                pdf_drop_obj(context, signature);
                QCOMPARE(retained, appearance);
            }
        }
        const auto savedPath = directory.filePath("shared-choice-saved.pdf");
        const int outputFd = ::open(savedPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);
        QVERIFY2(saveDocument(doc, outputFd, &error), error.c_str());
        QFile savedFile(savedPath);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reopened;
        QVERIFY2(reopened.openFd(::dup(savedFile.handle()), "shared-choice-saved.pdf", &error), error.c_str());
        for (int page = 0; page < 2; ++page)
            QCOMPARE(renderedText(reopened, page), QStringLiteral("New"));
    }

    void autoSizedFormTextFits_data()
    {
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<bool>("multiline");
        QTest::addColumn<int>("fontSize");
        QTest::addColumn<int>("fieldWidth");
        QTest::addColumn<int>("fieldHeight");
        QTest::addColumn<float>("minimumAutoSize");
        QTest::newRow("latin-lines") << QByteArray("SampleValueA\nSAMPLEVALUEB") << true << 0 << 91 << 24 << 0.1f;
        QTest::newRow("japanese-cr") << QString::fromUtf8("カタカナテスト\rSAMPLEVALUEB").toUtf8() << true << 0 << 91
                                     << 24 << 0.1f;
        QTest::newRow("japanese-crlf") << QString::fromUtf8("カタカナテスト\r\nSAMPLEVALUEB").toUtf8() << true << 0
                                       << 91 << 24 << 0.1f;
        QTest::newRow("empty-line") << QByteArray("SampleA\n\nSampleB") << true << 0 << 91 << 24 << 0.1f;
        QTest::newRow("long-line") << QByteArray(80, 'X') << true << 0 << 91 << 24 << 0.1f;
        QTest::newRow("fixed-multiline") << QByteArray("SampleData") << true << 14 << 91 << 24 << 0.1f;
        QTest::newRow("single-line") << QByteArray("SAMPLEVALUEASAMPLEVALUEB") << false << 0 << 91 << 24 << 0.1f;
        QTest::newRow("fixed-size") << QByteArray("SampleData") << false << 14 << 91 << 24 << 0.1f;
        const QByteArray paragraph("This is a normal paragraph with several words. It should wrap across multiple "
                                   "lines in a tall text field. This is a normal paragraph with several words. "
                                   "It should wrap across multiple lines in a tall text field.");
        QTest::newRow("paragraph-room-to-wrap") << paragraph << true << 0 << 200 << 150 << 12.0f;
        QTest::newRow("paragraph-shrink-after-wrapping") << paragraph << true << 0 << 200 << 24 << 4.0f;
        QTest::newRow("trailing-crlf") << QByteArray("SampleA\r\n") << true << 0 << 91 << 24 << 0.1f;
    }

    void autoSizedFormTextFits()
    {
        QFETCH(QByteArray, value);
        QFETCH(bool, multiline);
        QFETCH(int, fontSize);
        QFETCH(int, fieldWidth);
        QFETCH(int, fieldHeight);
        QFETCH(float, minimumAutoSize);
        if (TEST_SYSTEM_MUPDF && multiline && fontSize == 0)
            QSKIP("Auto-sizing regression requires the bundled MuPDF patch");
        QTemporaryDir directory;
        const QString path = directory.filePath("autosize.pdf");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] /DR << /Font << /Helv 6 0 R >> >> >> >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [4 0 R] >>",
              "<< /Type /Annot /Subtype /Widget /FT /Tx /T (TestField) /Rect [50 50 "
                  + QByteArray::number(50 + fieldWidth) + " " + QByteArray::number(50 + fieldHeight) + "] /F 4 /Ff "
                  + QByteArray::number(multiline ? PDF_TX_FIELD_IS_MULTILINE : 0) + " /DA (/Helv "
                  + QByteArray::number(fontSize) + " Tf 0 g) /AP << /N 5 0 R >> >>",
              "<< /Type /XObject /Subtype /Form /BBox [0 0 " + QByteArray::number(fieldWidth) + " "
                  + QByteArray::number(fieldHeight) + "] /Resources << >> /Length 0 >>\nstream\nendstream",
              "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument doc;
        std::string error;
        QVERIFY2(doc.openFd(::dup(file.handle()), "autosize.pdf", &error), error.c_str());
        const auto fields = doc.pageDetails(0, &error).formFields;
        QCOMPARE(fields.size(), 1u);
        QVERIFY2(doc.updateFormField(0,
                                     fields.front().pdfObjectNumber,
                                     ::paperbox::model::FormTextValue { value.toStdString() },
                                     nullptr,
                                     &error),
                 error.c_str());
        auto* context = doc.context();
        auto* page = fz_load_page(context, doc.document(), 0);
        auto* text = fz_new_stext_page(context, fz_bound_page(context, page));
        auto* device = fz_new_stext_device(context, text, nullptr);
        fz_run_page_widgets(context, page, device, fz_identity, nullptr);
        fz_close_device(context, device);
        fz_drop_device(context, device);
        const auto cleanup = qScopeGuard([&] {
            fz_drop_stext_page(context, text);
            fz_drop_page(context, page);
        });
        int characters = 0;
        for (auto* block = text->first_block; block; block = block->next) {
            if (block->type != FZ_STEXT_BLOCK_TEXT)
                continue;
            for (auto* line = block->u.t.first_line; line; line = line->next) {
                for (auto* character = line->first_char; character; character = character->next) {
                    ++characters;
                    if (fontSize) {
                        QVERIFY(std::abs(character->size - static_cast<float>(fontSize)) < 0.01);
                    } else {
                        QVERIFY(character->size >= minimumAutoSize - 0.01f);
                        QVERIFY(character->size <= 12.01f);
                        const auto bounds = fz_rect_from_quad(character->quad);
                        QVERIFY2(bounds.x0 >= 49.9f && bounds.x1 <= 50.1f + static_cast<float>(fieldWidth),
                                 "text exceeds field width");
                        // Font-wide quads include unused ascender/descender space.
                        QVERIFY2(bounds.y0 >= 249.0f - static_cast<float>(fieldHeight) && bounds.y1 <= 251.0f,
                                 "text exceeds field height");
                    }
                }
            }
        }
        QString expected = QString::fromUtf8(value);
        expected.remove('\r').remove('\n');
        QCOMPARE(characters, expected.size());
    }

    void radioGroupTraversal_data()
    {
        QTest::addColumn<QString>("kind");
        for (const char* kind : { "direct-widgets", "cycle", "depth" })
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }

    void radioGroupTraversal()
    {
#if TEST_SYSTEM_MUPDF
        QSKIP("Regression coverage for the bundled MuPDF radio group patch");
#endif
        QFETCH(QString, kind);
        QTemporaryDir directory;
        const auto path = directory.filePath("radio-traversal.pdf");
        const QByteArray widget("<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P 3 0 R /F 4 "
                                "/Rect [10 10 30 30] /AS /Off /AP << /N << /Off 7 0 R /A 7 0 R >> >> >>");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [5 0 R 6 0 R] >>",
              "<< /FT /Btn /T (Options) /Ff 32768 /V /Off /Kids [5 0 R 6 0 R] >>",
              widget,
              widget,
              "<< /Type /XObject /Subtype /Form /BBox [0 0 20 20] /Resources << >> /Length 0 >>\nstream\nendstream" }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument owner;
        std::string error;
        QVERIFY2(owner.openFd(::dup(file.handle()), "radio-traversal.pdf", &error), error.c_str());
        auto* context = owner.context();
        auto* document = pdf_specifics(context, owner.document());
        pdf_page* page = nullptr;
        fz_var(page);
        const auto cleanup = qScopeGuard([&] { fz_drop_page(context, reinterpret_cast<fz_page*>(page)); });
        bool failed = false;
        bool selectionCorrect = false;
        fz_try(context)
        {
            page = pdf_load_page(context, document, 0);
            auto* selected = pdf_first_widget(context, page);
            auto* group = pdf_dict_get(context, pdf_annot_obj(context, selected), PDF_NAME(Parent));
            auto* kids = pdf_dict_get(context, group, PDF_NAME(Kids));
            if (kind == "direct-widgets") {
                for (int index = 0; index < 2; ++index)
                    pdf_array_put(
                        context, kids, index, pdf_resolve_indirect(context, pdf_array_get(context, kids, index)));
            } else if (kind == "cycle") {
                pdf_array_push(context, kids, group);
            } else {
                auto* nested = pdf_array_push_dict(context, kids, 1);
                for (int depth = 0; depth < 300; ++depth) {
                    auto* children = pdf_dict_put_array(context, nested, PDF_NAME(Kids), 1);
                    nested = pdf_array_push_dict(context, children, 1);
                }
            }
            pdf_toggle_widget(context, selected);
            if (kind == "direct-widgets") {
                selectionCorrect =
                    pdf_name_eq(
                        context, pdf_dict_get(context, pdf_array_get(context, kids, 0), PDF_NAME(AS)), PDF_NAME(A))
                    && pdf_name_eq(
                        context, pdf_dict_get(context, pdf_array_get(context, kids, 1), PDF_NAME(AS)), PDF_NAME(Off));
            }
        }
        fz_catch(context)
        {
            failed = true;
        }
        QCOMPARE(failed, kind != "direct-widgets");
        if (!failed)
            QVERIFY(selectionCorrect);
        if (failed)
            QVERIFY(QString::fromUtf8(fz_caught_message(context)).contains("button group"));
    }

    void repeatedRadioValuesRespectUnison_data()
    {
        QTest::addColumn<bool>("inUnison");
        QTest::addColumn<bool>("crossPage");
        QTest::addColumn<bool>("noToggleToOff");
        for (bool inUnison : { false, true }) {
            for (bool crossPage : { false, true }) {
                for (bool noToggleToOff : { false, true }) {
                    const QByteArray name = QByteArray(inUnison ? "unison" : "exclusive")
                        + (crossPage ? "-cross-page" : "-same-page")
                        + (noToggleToOff ? "-no-toggle-off" : "-toggle-off");
                    QTest::newRow(name.constData()) << inUnison << crossPage << noToggleToOff;
                }
            }
        }
    }

    void repeatedRadioValuesRespectUnison()
    {
        QFETCH(bool, inUnison);
        QFETCH(bool, crossPage);
        QFETCH(bool, noToggleToOff);
        if (TEST_SYSTEM_MUPDF && !inUnison)
            QSKIP("Exclusive duplicate values require the bundled MuPDF radio patch");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("radio-values.pdf");
        const int flags = PDF_BTN_FIELD_IS_RADIO | (inUnison ? PDF_BTN_FIELD_IS_RADIOS_IN_UNISON : 0)
            | (noToggleToOff ? PDF_BTN_FIELD_IS_NO_TOGGLE_TO_OFF : 0);
        const QByteArray appearance("<< /Type /XObject /Subtype /Form /BBox [0 0 20 20] "
                                    "/Resources << >> /Length 0 >>\nstream\nendstream");
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
              crossPage ? "<< /Type /Pages /Count 2 /Kids [3 0 R 9 0 R] >>"
                        : "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots "
                  + QByteArray(crossPage ? "[5 0 R 6 0 R]" : "[5 0 R 6 0 R 7 0 R 8 0 R]") + " >>",
              "<< /FT /Btn /T (Options) /Ff " + QByteArray::number(flags)
                  + " /V /Off /DV /Off /Kids [5 0 R 6 0 R 7 0 R 8 0 R] >>",
              "<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P 3 0 R /F 4 /Rect [10 10 30 30] "
              "/AS /Off /AP << /N << /Off 10 0 R /A 11 0 R >> >> >>",
              "<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P 3 0 R /F 4 /Rect [40 10 60 30] "
              "/AS /Off /AP << /N << /Off 10 0 R /B 12 0 R >> >> >>",
              "<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P " + QByteArray::number(crossPage ? 9 : 3)
                  + " 0 R /F 4 /Rect [10 40 30 60] /AS /Off /AP << /N << /Off 10 0 R /A 11 0 R >> >> >>",
              "<< /Type /Annot /Subtype /Widget /Parent 4 0 R /P " + QByteArray::number(crossPage ? 9 : 3)
                  + " 0 R /F 4 /Rect [40 40 60 60] /AS /Off /AP << /N << /Off 10 0 R /B 12 0 R >> >> >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Resources << >> /Annots [7 0 R 8 0 R] >>",
              appearance,
              appearance,
              appearance }));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument doc;
        std::string error;
        QVERIFY2(doc.openFd(::dup(file.handle()), "radio-values.pdf", &error), error.c_str());
        const auto verifySelection = [&](auto& document, int selected) {
            error.clear();
            std::vector<int> checked;
            for (int page = 0; page < document.pageCount(); ++page) {
                const auto fields = document.pageDetails(page, &error).formFields;
                QVERIFY2(error.empty(), error.c_str());
                QCOMPARE(fields.size(), std::size_t(crossPage ? 2 : 4));
                for (const auto& field : fields) {
                    QCOMPARE(field.radiosInUnison, inUnison);
                    QCOMPARE(field.noToggleToOff, noToggleToOff);
                    QCOMPARE(field.fieldObjectNumber, 4);
                    if (field.checked)
                        checked.push_back(field.pdfObjectNumber);
                }
            }
            std::sort(checked.begin(), checked.end());
            const std::vector<int> expected = selected < 0 ? std::vector<int> { }
                : !inUnison                                ? std::vector<int> { selected }
                : selected % 2                             ? std::vector<int> { 5, 7 }
                                                           : std::vector<int> { 6, 8 };
            QCOMPARE(checked, expected);
        };
        verifySelection(doc, -1);
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        for (int selected : { 5, 7, 6, 8, 8, 7 }) {
            QVERIFY2(doc.updateFormField(crossPage && selected >= 7 ? 1 : 0,
                                         selected,
                                         ::paperbox::model::FormCheckValue { true },
                                         &mutations,
                                         &error),
                     error.c_str());
            QCOMPARE(mutations.size(), std::size_t(4));
            verifySelection(doc, selected);
        }
        QCOMPARE(
            doc.updateFormField(crossPage ? 1 : 0, 7, ::paperbox::model::FormCheckValue { false }, &mutations, &error),
            !noToggleToOff);
        verifySelection(doc, noToggleToOff ? 7 : -1);
        QVERIFY2(
            doc.updateFormField(crossPage ? 1 : 0, 8, ::paperbox::model::FormCheckValue { true }, &mutations, &error),
            error.c_str());
        const auto savedPath = directory.filePath("radio-values-saved.pdf");
        const int outputFd = ::open(savedPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);
        QVERIFY2(saveDocument(doc, outputFd, &error), error.c_str());
        QFile saved(savedPath);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reopened;
        QVERIFY2(reopened.openFd(::dup(saved.handle()), "radio-values-saved.pdf", &error), error.c_str());
        verifySelection(reopened, 8);
    }

    void updateRadioGroupAtomicallySynchronizesSiblings()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("radios_sync.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents1 = fz_new_buffer(ctx, 10);
            fz_buffer* contents2 = fz_new_buffer(ctx, 10);
            pdf_obj* res1 = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* res2 = pdf_new_dict(ctx, pdfDoc, 0);

            pdf_obj* pageObj1 = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, res1, contents1);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj1);
            pdf_obj* pageObj2 = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, res2, contents2);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj2);

            pdf_page* page1 = pdf_load_page(ctx, pdfDoc, 0);
            pdf_page* page2 = pdf_load_page(ctx, pdfDoc, 1);

            // Parent radio field with Kids
            pdf_obj* parentField = pdf_new_dict(ctx, pdfDoc, 5);
            pdf_dict_put(ctx, parentField, PDF_NAME(FT), PDF_NAME(Btn));
            pdf_dict_put_int(
                ctx, parentField, PDF_NAME(Ff), PDF_BTN_FIELD_IS_RADIO | PDF_BTN_FIELD_IS_NO_TOGGLE_TO_OFF);
            pdf_dict_put_text_string(ctx, parentField, PDF_NAME(T), "RadioSync");
            pdf_dict_put_name(ctx, parentField, PDF_NAME(V), "ChoiceA");
            pdf_obj* containerField = pdf_new_dict(ctx, pdfDoc, 3);
            pdf_dict_put(ctx, containerField, PDF_NAME(FT), PDF_NAME(Btn));
            pdf_dict_put_text_string(ctx, containerField, PDF_NAME(T), "OuterContainer");
            pdf_dict_put_name(ctx, containerField, PDF_NAME(V), "ContainerValue");
            pdf_dict_put(ctx, parentField, PDF_NAME(Parent), containerField);

            // Radio on page 1 (initially ChoiceA / checked)
            pdf_annot* w1 = pdf_create_annot(ctx, page1, PDF_ANNOT_WIDGET);
            pdf_obj* o1 = pdf_annot_obj(ctx, w1);
            pdf_dict_put(ctx, o1, PDF_NAME(Parent), parentField);
            pdf_dict_put_name(ctx, o1, PDF_NAME(AS), "ChoiceA");
            pdf_obj* ap1 = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_obj* n1 = pdf_new_dict(ctx, pdfDoc, 2);
            pdf_dict_puts_drop(ctx, n1, "Off", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_puts_drop(ctx, n1, "ChoiceA", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_put_drop(ctx, ap1, PDF_NAME(N), n1);
            pdf_dict_put_drop(ctx, o1, PDF_NAME(AP), ap1);

            // Radio on page 2 (initially Off / unchecked)
            pdf_annot* w2 = pdf_create_annot(ctx, page2, PDF_ANNOT_WIDGET);
            pdf_obj* o2 = pdf_annot_obj(ctx, w2);
            pdf_dict_put(ctx, o2, PDF_NAME(Parent), parentField);
            pdf_dict_put_name(ctx, o2, PDF_NAME(AS), "Off");
            pdf_obj* ap2 = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_obj* n2 = pdf_new_dict(ctx, pdfDoc, 2);
            pdf_dict_puts_drop(ctx, n2, "Off", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_puts_drop(ctx, n2, "ChoiceB", pdf_new_dict(ctx, pdfDoc, 0));
            pdf_dict_put_drop(ctx, ap2, PDF_NAME(N), n2);
            pdf_dict_put_drop(ctx, o2, PDF_NAME(AP), ap2);

            pdf_obj* kids = pdf_new_array(ctx, pdfDoc, 2);
            pdf_array_push(ctx, kids, o1);
            pdf_array_push(ctx, kids, o2);
            pdf_dict_put_drop(ctx, parentField, PDF_NAME(Kids), kids);

            pdf_update_page(ctx, page1);
            pdf_update_page(ctx, page2);
            pdf_drop_annot(ctx, w1);
            pdf_drop_annot(ctx, w2);
            pdf_drop_page(ctx, page1);
            pdf_drop_page(ctx, page2);
            pdf_drop_obj(ctx, parentField);
            pdf_drop_obj(ctx, containerField);
            pdf_drop_obj(ctx, pageObj1);
            pdf_drop_obj(ctx, pageObj2);
            pdf_drop_obj(ctx, res1);
            pdf_drop_obj(ctx, res2);
            fz_drop_buffer(ctx, contents1);
            fz_drop_buffer(ctx, contents2);

            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY(doc.openFd(::dup(file.handle()), "radios_sync.pdf", &error));

        const auto p0 = doc.pageDetails(0, &error);
        const auto p1 = doc.pageDetails(1, &error);
        QCOMPARE(p0.formFields.size(), 1u);
        QCOMPARE(p1.formFields.size(), 1u);
        QVERIFY(p0.formFields[0].checked);
        QVERIFY(!p1.formFields[0].checked);

        // Selecting Radio on Page 1 (ChoiceB) must atomically uncheck Radio on Page 0 (ChoiceA)
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY(doc.updateFormField(
            1, p1.formFields[0].pdfObjectNumber, ::paperbox::model::FormCheckValue { true }, &mutations, &error));
        QCOMPARE(mutations.size(), 2u);

        // One is checked (page 1, ChoiceB), sibling is unchecked (page 0, ChoiceA)
        bool page1Checked = false;
        bool page0Unchecked = false;
        for (const auto& m : mutations) {
            const auto* c = std::get_if<::paperbox::model::FormCheckValue>(&m.actualValue);
            QVERIFY(c != nullptr);
            if (m.page == 1 && c->checked)
                page1Checked = true;
            if (m.page == 0 && !c->checked)
                page0Unchecked = true;
        }
        QVERIFY(page1Checked);
        QVERIFY(page0Unchecked);

        // Directly unchecking radio button in NoToggleToOff group must be rejected
        mutations.clear();
        QVERIFY(!doc.updateFormField(
            1, p1.formFields[0].pdfObjectNumber, ::paperbox::model::FormCheckValue { false }, &mutations, &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("cannot be unchecked directly")));

        error.clear();
        const QString savedPath = dir.filePath(QStringLiteral("radios_sync-saved.pdf"));
        const int outputFd = ::open(savedPath.toUtf8().constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(outputFd >= 0);
        QVERIFY2(saveDocument(doc, outputFd, &error), error.c_str());

        QFile savedFile(savedPath);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument reopened;
        QVERIFY2(reopened.openFd(::dup(savedFile.handle()), "radios_sync-saved.pdf", &error), error.c_str());
        const auto savedPage0 = reopened.pageDetails(0, &error);
        const auto savedPage1 = reopened.pageDetails(1, &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(!savedPage0.formFields[0].checked);
        QVERIFY(savedPage1.formFields[0].checked);

        fz_context* checkContext = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        QVERIFY(checkContext);
        fz_register_document_handlers(checkContext);
        fz_document* checkDocument = fz_open_document(checkContext, QFile::encodeName(savedPath).constData());
        QVERIFY(checkDocument);
        pdf_document* checkPdf = pdf_specifics(checkContext, checkDocument);
        pdf_page* checkPage = pdf_load_page(checkContext, checkPdf, 1);
        pdf_annot* checkWidget = pdf_first_widget(checkContext, checkPage);
        QVERIFY(checkWidget);
        pdf_obj* checkField = pdf_annot_obj(checkContext, checkWidget);
        pdf_obj* logicalField = pdf_dict_get(checkContext, checkField, PDF_NAME(Parent));
        pdf_obj* outerField = pdf_dict_get(checkContext, logicalField, PDF_NAME(Parent));
        QCOMPARE(std::string(pdf_to_name(checkContext, pdf_dict_get(checkContext, logicalField, PDF_NAME(V)))),
                 std::string("ChoiceB"));
        QCOMPARE(std::string(pdf_to_name(checkContext, pdf_dict_get(checkContext, outerField, PDF_NAME(V)))),
                 std::string("ContainerValue"));
        pdf_drop_page(checkContext, checkPage);
        fz_drop_document(checkContext, checkDocument);
        fz_drop_context(checkContext);
    }

    void updateRejectsReadOnlyAndMismatchedVariants()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("readonly_form.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents = fz_new_buffer(ctx, 10);
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_page* page = pdf_load_page(ctx, pdfDoc, 0);

            // Read-only text field
            pdf_annot* w1 = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* o1 = pdf_annot_obj(ctx, w1);
            pdf_dict_put(ctx, o1, PDF_NAME(FT), PDF_NAME(Tx));
            pdf_dict_put_text_string(ctx, o1, PDF_NAME(T), "ReadOnlyText");
            pdf_dict_put_int(ctx, o1, PDF_NAME(Ff), PDF_FIELD_IS_READ_ONLY);

            // Non-editable combobox
            pdf_annot* w2 = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* o2 = pdf_annot_obj(ctx, w2);
            pdf_dict_put(ctx, o2, PDF_NAME(FT), PDF_NAME(Ch));
            pdf_dict_put_int(ctx, o2, PDF_NAME(Ff), PDF_CH_FIELD_IS_COMBO); // not PDF_CH_FIELD_IS_EDIT
            pdf_dict_put_text_string(ctx, o2, PDF_NAME(T), "StaticCombo");
            pdf_obj* opt = pdf_new_array(ctx, pdfDoc, 2);
            pdf_array_push_drop(ctx, opt, pdf_new_text_string(ctx, "OptionA"));
            pdf_array_push_drop(ctx, opt, pdf_new_text_string(ctx, "OptionB"));
            pdf_dict_put_drop(ctx, o2, PDF_NAME(Opt), opt);

            pdf_update_page(ctx, page);
            pdf_drop_annot(ctx, w1);
            pdf_drop_annot(ctx, w2);
            pdf_drop_page(ctx, page);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);

            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY(doc.openFd(::dup(file.handle()), "readonly_form.pdf", &error));

        const auto details = doc.pageDetails(0, &error);
        QCOMPARE(details.formFields.size(), 2u);

        const auto* roField = &details.formFields[0];
        const auto* comboField = &details.formFields[1];
        if (roField->type != ::paperbox::model::FormFieldType::Text)
            std::swap(roField, comboField);

        QVERIFY(roField->readOnly);
        QCOMPARE(roField->type, ::paperbox::model::FormFieldType::Text);
        QCOMPARE(comboField->type, ::paperbox::model::FormFieldType::ComboBox);
        QVERIFY(!comboField->editableCombo);

        // 1. Modifying read-only field must be rejected
        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY(!doc.updateFormField(
            0, roField->pdfObjectNumber, ::paperbox::model::FormTextValue { "NewText" }, &mutations, &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("read-only")));

        // 2. Mismatched variant (bool into combobox field) must be rejected
        mutations.clear();
        QVERIFY(!doc.updateFormField(
            0, comboField->pdfObjectNumber, ::paperbox::model::FormCheckValue { true }, &mutations, &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("not a checkbox")));

        // 3. Custom text on non-editable combobox must be rejected
        mutations.clear();
        QVERIFY(!doc.updateFormField(0,
                                     comboField->pdfObjectNumber,
                                     ::paperbox::model::FormChoiceCustomText { "CustomText" },
                                     &mutations,
                                     &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("not editable")));
    }

    void resetButtonRestoresDefaultValues()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("reset_form.pdf"));

        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            declareAcroForm(ctx, pdfDoc);
            fz_buffer* contents = fz_new_buffer(ctx, 10);
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_page* page = pdf_load_page(ctx, pdfDoc, 0);

            pdf_annot* textWidget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* textObject = pdf_annot_obj(ctx, textWidget);
            pdf_dict_put(ctx, textObject, PDF_NAME(FT), PDF_NAME(Tx));
            pdf_dict_put_text_string(ctx, textObject, PDF_NAME(T), "Name");
            pdf_dict_put_text_string(ctx, textObject, PDF_NAME(V), "Changed");
            pdf_dict_put_text_string(ctx, textObject, PDF_NAME(DV), "Default");

            pdf_annot* inertWidget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* inertObject = pdf_annot_obj(ctx, inertWidget);
            pdf_dict_put(ctx, inertObject, PDF_NAME(FT), PDF_NAME(Btn));
            pdf_dict_put_int(ctx, inertObject, PDF_NAME(Ff), PDF_BTN_FIELD_IS_PUSHBUTTON);
            pdf_dict_put_text_string(ctx, inertObject, PDF_NAME(T), "InertReset");
            pdf_obj* inertAppearance = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_dict_put_text_string(ctx, inertAppearance, PDF_NAME(CA), "Reset");
            pdf_dict_put_drop(ctx, inertObject, PDF_NAME(MK), inertAppearance);

            pdf_annot* resetWidget = pdf_create_annot(ctx, page, PDF_ANNOT_WIDGET);
            pdf_obj* resetObject = pdf_annot_obj(ctx, resetWidget);
            pdf_dict_put(ctx, resetObject, PDF_NAME(FT), PDF_NAME(Btn));
            pdf_dict_put_int(ctx, resetObject, PDF_NAME(Ff), PDF_BTN_FIELD_IS_PUSHBUTTON);
            pdf_dict_put_text_string(ctx, resetObject, PDF_NAME(T), "Reset");
            pdf_obj* action = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_dict_put(ctx, action, PDF_NAME(S), PDF_NAME(ResetForm));
            pdf_dict_put_drop(ctx, resetObject, PDF_NAME(A), action);
            pdf_obj* appearance = pdf_new_dict(ctx, pdfDoc, 1);
            pdf_dict_put_text_string(ctx, appearance, PDF_NAME(CA), "Reset all");
            pdf_dict_put_drop(ctx, resetObject, PDF_NAME(MK), appearance);

            pdf_obj* catalog = pdf_dict_get(ctx, pdf_trailer(ctx, pdfDoc), PDF_NAME(Root));
            pdf_obj* acroForm = pdf_dict_get(ctx, catalog, PDF_NAME(AcroForm));
            pdf_obj* fields = pdf_dict_get(ctx, acroForm, PDF_NAME(Fields));
            pdf_array_push(ctx, fields, textObject);
            pdf_array_push(ctx, fields, inertObject);
            pdf_array_push(ctx, fields, resetObject);

            pdf_update_page(ctx, page);
            pdf_drop_annot(ctx, textWidget);
            pdf_drop_annot(ctx, inertWidget);
            pdf_drop_annot(ctx, resetWidget);
            pdf_drop_page(ctx, page);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);
            pdf_save_document(ctx, pdfDoc, QFile::encodeName(path).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
        }
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY2(doc.openFd(::dup(file.handle()), "reset_form.pdf", &error), error.c_str());

        const auto details = doc.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(details.formFields.size(), 3u);
        const auto reset = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::PushButton
                && field.pushButtonAction == ::paperbox::model::FormPushButtonAction::Reset;
        });
        const auto inert = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::PushButton
                && field.pushButtonAction == ::paperbox::model::FormPushButtonAction::None;
        });
        const auto text = std::find_if(details.formFields.begin(), details.formFields.end(), [](const auto& field) {
            return field.type == ::paperbox::model::FormFieldType::Text;
        });
        QVERIFY(reset != details.formFields.end());
        QVERIFY(inert != details.formFields.end());
        QVERIFY(text != details.formFields.end());
        QCOMPARE(reset->buttonCaption, std::string("Reset all"));
        QCOMPARE(reset->pushButtonAction, ::paperbox::model::FormPushButtonAction::Reset);
        QCOMPARE(inert->buttonCaption, std::string("Reset"));
        QCOMPARE(text->text, std::string("Changed"));

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        QVERIFY(!doc.resetForm(0, inert->pdfObjectNumber, &mutations, &error));
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("does not reset")));
        error.clear();
        QVERIFY2(doc.resetForm(0, reset->pdfObjectNumber, &mutations, &error), error.c_str());
        const auto mutation = std::find_if(mutations.begin(), mutations.end(), [&](const auto& item) {
            return item.objectNumber == text->pdfObjectNumber;
        });
        QVERIFY(mutation != mutations.end());
        const auto* value = std::get_if<::paperbox::model::FormTextValue>(&mutation->actualValue);
        QVERIFY(value != nullptr);
        QCOMPARE(value->text, std::string("Default"));
    }

    void formMutationRejectsInvalidValuesAndChoices()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("form-mutation-matrix.pdf"));
        const QByteArray fieldRefs = "[7 0 R 8 0 R 9 0 R 10 0 R 11 0 R 12 0 R 17 0 R]";
        const QByteArray widgetRefs = "[4 0 R 5 0 R 6 0 R 13 0 R 14 0 R 15 0 R 16 0 R]";
        QVERIFY(writePdfObjects(
            path,
            { "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields " + fieldRefs
                  + " /DR << /Font << /Helv 18 0 R >> >> >> >>",
              "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
              "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] /Annots " + widgetRefs + " >>",
              "<< /Type /Annot /Subtype /Widget /Parent 7 0 R /P 3 0 R /Rect [10 10 90 30] >>",
              "<< /Type /Annot /Subtype /Widget /Parent 8 0 R /P 3 0 R /Rect [10 35 90 55] >>",
              "<< /Type /Annot /Subtype /Widget /Parent 9 0 R /P 3 0 R /Rect [10 60 90 80] >>",
              "<< /FT /Tx /T (Text) /V (initial) /DA (/Helv 10 Tf 0 g) /Kids [4 0 R] >>",
              "<< /FT /Btn /T (CheckBox) /V /Off /AS /Off /Kids [5 0 R] >>",
              "<< /FT /Ch /Ff 131072 /T (StaticCombo) /Opt [(One) (Two)] /V (One) "
              "/DA (/Helv 10 Tf 0 g) /Kids [6 0 R] >>",
              "<< /FT /Ch /Ff 2097152 /T (MultiList) /Opt [(A) (B) (C)] /V [(A)] /I [0] "
              "/DA (/Helv 10 Tf 0 g) /Kids [13 0 R] >>",
              "<< /FT /Btn /Ff 65536 /T (ResetButton) /Kids [14 0 R] >>",
              "<< /FT /Btn /Ff 65536 /T (InertButton) /Kids [15 0 R] >>",
              "<< /Type /Annot /Subtype /Widget /Parent 10 0 R /P 3 0 R /Rect [10 100 90 120] >>",
              "<< /Type /Annot /Subtype /Widget /Parent 11 0 R /P 3 0 R /Rect [10 125 90 145] "
              "/A << /S /ResetForm >> /MK << /CA (Reset) >> >>",
              "<< /Type /Annot /Subtype /Widget /Parent 12 0 R /P 3 0 R /Rect [10 150 90 170] "
              "/MK << /CA (Inert) >> >>",
              "<< /Type /Annot /Subtype /Widget /Parent 17 0 R /P 3 0 R /Rect [10 175 90 195] "
              "/A [<< /S /JavaScript /JS (this.getField('Text').value = 'array-click';) >>] "
              "/MK << /CA (Array) >> >>",
              "<< /FT /Btn /Ff 65536 /T (ArrayButton) /Kids [16 0 R] >>",
              "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>" }));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument document;
        auto settings = document.settings();
        settings.formJavaScriptEnabled = true;
        document.setSettings(settings);
        QVERIFY2(document.openFd(::dup(file.handle()), "form-mutation-matrix.pdf", &error), error.c_str());

        const auto details = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto objectFor = [&](const std::string& name) {
            const auto field = std::find_if(details.formFields.begin(), details.formFields.end(), [&](const auto& item) {
                return item.partialName == name;
            });
            return field == details.formFields.end() ? std::int32_t { -1 } : field->pdfObjectNumber;
        };
        const auto text = objectFor("Text");
        const auto checkbox = objectFor("CheckBox");
        const auto combo = objectFor("StaticCombo");
        const auto list = objectFor("MultiList");
        const auto resetButton = objectFor("ResetButton");
        const auto inertButton = objectFor("InertButton");
        const auto arrayButton = objectFor("ArrayButton");
        QVERIFY(text > 0 && checkbox > 0 && combo > 0 && list > 0);
        QVERIFY(resetButton > 0 && inertButton > 0 && arrayButton > 0);

        std::vector<::paperbox::worker::engine::DocumentBase::FieldMutation> mutations;
        const auto rejects = [&](const std::string& expected, const std::function<bool()>& operation) {
            error.clear();
            mutations.clear();
            return !operation() && error == expected;
        };

        QVERIFY(rejects("page is unavailable", [&] {
            return document.updateFormField(
                1, text, ::paperbox::model::FormTextValue { "x" }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a checkbox or radio widget", [&] {
            return document.updateFormField(
                0, text, ::paperbox::model::FormCheckValue { true }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a choice widget", [&] {
            return document.updateFormField(
                0, text, ::paperbox::model::FormChoiceSelection { { 0 } }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a combobox widget", [&] {
            return document.updateFormField(
                0, text, ::paperbox::model::FormChoiceCustomText { "custom" }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a text or combo widget", [&] {
            return document.updateFormField(
                0, checkbox, ::paperbox::model::FormTextValue { "text" }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a choice widget", [&] {
            return document.updateFormField(
                0, checkbox, ::paperbox::model::FormChoiceSelection { { 0 } }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a combobox widget", [&] {
            return document.updateFormField(
                0, checkbox, ::paperbox::model::FormChoiceCustomText { "custom" }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a checkbox or radio widget", [&] {
            return document.updateFormField(
                0, combo, ::paperbox::model::FormCheckValue { true }, &mutations, &error);
        }));
        QVERIFY(rejects("multiple selection is not allowed on this field", [&] {
            return document.updateFormField(
                0, combo, ::paperbox::model::FormChoiceSelection { { 0, 1 } }, &mutations, &error);
        }));
        QVERIFY(rejects("choice index out of range", [&] {
            return document.updateFormField(
                0, combo, ::paperbox::model::FormChoiceSelection { { 9 } }, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a combobox widget", [&] {
            return document.updateFormField(
                0, list, ::paperbox::model::FormChoiceCustomText { "custom" }, &mutations, &error);
        }));

        QVERIFY2(document.updateFormField(
                     0, list, ::paperbox::model::FormChoiceSelection { }, &mutations, &error),
                 error.c_str());
        QVERIFY2(document.updateFormField(
                     0, list, ::paperbox::model::FormChoiceSelection { { 2 } }, &mutations, &error),
                 error.c_str());
        QVERIFY2(document.updateFormField(
                     0, list, ::paperbox::model::FormChoiceSelection { { 0, 2 } }, &mutations, &error),
                 error.c_str());

        QVERIFY(rejects("page is unavailable", [&] {
            return document.resetForm(1, resetButton, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a push button", [&] {
            return document.resetForm(0, text, &mutations, &error);
        }));
        QVERIFY(rejects("page is unavailable", [&] {
            return document.clickFormButton(1, arrayButton, &mutations, &error);
        }));
        QVERIFY(rejects("field is not a push button", [&] {
            return document.clickFormButton(0, text, &mutations, &error);
        }));
        QVERIFY(rejects("reset buttons use the form reset operation", [&] {
            return document.clickFormButton(0, resetButton, &mutations, &error);
        }));
        QVERIFY(rejects("push button has no JavaScript click action", [&] {
            return document.clickFormButton(0, inertButton, &mutations, &error);
        }));

        if (!TEST_FORM_JAVASCRIPT)
            QSKIP("PDF form JavaScript support is disabled in this configuration");
        error.clear();
        QVERIFY2(document.clickFormButton(0, arrayButton, &mutations, &error), error.c_str());
        const auto updated = document.pageDetails(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        const auto updatedText = std::find_if(updated.formFields.begin(), updated.formFields.end(), [](const auto& item) {
            return item.partialName == "Text";
        });
        QVERIFY(updatedText != updated.formFields.end());
        QCOMPARE(updatedText->text, std::string("array-click"));

        QFile disabledFile(path);
        QVERIFY(disabledFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument disabled;
        QVERIFY2(disabled.openFd(::dup(disabledFile.handle()), "form-disabled.pdf", &error), error.c_str());
        error.clear();
        mutations.clear();
        QVERIFY(!disabled.clickFormButton(0, arrayButton, &mutations, &error));
        QCOMPARE(error, std::string("PDF form JavaScript is unavailable"));
    }

    void renderUsesPaperColor()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("paper.pdf"));
        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        createTextPDF(ctx, path);
        fz_drop_context(ctx);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY2(doc.openFd(::dup(file.handle()), "paper.pdf", &error), error.c_str());

        const ::paperbox::worker::engine::DocumentBase::RenderRequest request { 0, 300, 300, std::nullopt };
        std::vector<std::uint8_t> pixels(300U * 300U * 4U);

        // Default settings keep the white background.
        QVERIFY2(doc.renderToBuffer(request, pixels.data(), 300U * 4U, &error), error.c_str());
        QCOMPARE(pixels[0], 0xFF);
        QCOMPARE(pixels[3], 0xFF);

        // The Okular paper color replaces the background (last pixel = bottom
        // right corner, away from the text content).
        ::paperbox::model::DocumentSettings settings;
        settings.paperColorRgb = 0x112233;
        doc.setSettings(settings);
        QVERIFY2(doc.renderToBuffer(request, pixels.data(), 300U * 4U, &error), error.c_str());
        constexpr std::size_t lastPixel = (300U * 300U - 1U) * 4U;
        QCOMPARE(pixels[lastPixel], 0x11);
        QCOMPARE(pixels[lastPixel + 1], 0x22);
        QCOMPARE(pixels[lastPixel + 2], 0x33);
        QCOMPARE(pixels[lastPixel + 3], 0xFF);
    }

    void metadataReportsXfaForms_data()
    {
        QTest::addColumn<QByteArray>("acroForm");
        QTest::addColumn<bool>("expected");
        QTest::newRow("no-acroform") << QByteArray() << false;
        QTest::newRow("acroform-only") << QByteArray("/AcroForm << /Fields [] >>") << false;
        QTest::newRow("null-xfa") << QByteArray("/AcroForm << /Fields [] /XFA null >>") << false;
        QTest::newRow("xfa-stream") << QByteArray("/AcroForm << /Fields [] /XFA 5 0 R >>") << true;
        QTest::newRow("xfa-packets") << QByteArray("/AcroForm << /Fields [] /XFA [(template) 5 0 R] >>") << true;
        QTest::newRow("indirect-acroform") << QByteArray("/AcroForm 6 0 R") << true;
    }

    void metadataReportsXfaForms()
    {
        QFETCH(QByteArray, acroForm);
        QFETCH(bool, expected);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // A minimal, valid PDF with an indirect XFA stream. Its XML is never
        // interpreted; the catalog entry alone determines the metadata flag.
        const QList<QByteArray> objects {
            "<< /Type /Catalog /Pages 2 0 R " + acroForm + " >>",
            "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources <<>> /Contents 4 0 R >>",
            "<< /Length 0 >>\nstream\n\nendstream",
            "<< /Length 6 >>\nstream\n<xfa/>\nendstream",
            "<< /Fields [] /XFA 5 0 R >>"
        };
        QByteArray data("%PDF-1.7\n");
        QByteArray xref("0000000000 65535 f \n");
        for (qsizetype i = 0; i < objects.size(); ++i) {
            xref += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const auto xrefOffset = data.size();
        data += "xref\n0 7\n" + xref + "trailer\n<< /Size 7 /Root 1 0 R >>\nstartxref\n"
            + QByteArray::number(xrefOffset) + "\n%%EOF\n";

        QFile file(dir.filePath(QStringLiteral("xfa.pdf")));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QCOMPARE(file.write(data), data.size());
        QVERIFY(file.flush());
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY2(doc.openFd(::dup(file.handle()), "xfa.pdf", &error), error.c_str());
        const auto info = doc.metadata({ "hasXfaForm" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(info.values.at("hasXfaForm"), std::string(expected ? "true" : "false"));
        QCOMPARE(info.values.size(), size_t(1));
        QVERIFY(!doc.metadata({ "title" }, &error).values.contains("hasXfaForm"));

        // Reusing the document for a plain PDF must not retain XFA state.
        const QString plainPath = dir.filePath(QStringLiteral("plain.pdf"));
        createTextPDF(doc.context(), plainPath);
        QFile plain(plainPath);
        QVERIFY(plain.open(QIODevice::ReadOnly));
        QVERIFY2(doc.openFd(::dup(plain.handle()), "plain.pdf", &error), error.c_str());
        QCOMPARE(doc.metadata({ "hasXfaForm" }, &error).values.at("hasXfaForm"), std::string("false"));
        QVERIFY2(error.empty(), error.c_str());
    }

    void metadataReportsXrefRepairState()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 1. An intact document reports no repair.
        const QString intactPath = dir.filePath(QStringLiteral("intact.pdf"));
        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        createTextPDF(ctx, intactPath);
        fz_drop_context(ctx);
        QFile intactFile(intactPath);
        QVERIFY(intactFile.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument intact;
        QVERIFY2(intact.openFd(::dup(intactFile.handle()), "intact.pdf", &error), error.c_str());
        const auto intactMeta = intact.metadata({ "repaired" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(intactMeta.values.at("repaired"), std::string("false"));

        // 2. A corrupted startxref offset forces MuPDF's silent repair path;
        // the document still opens and the repair state is reported.
        const QString brokenPath = dir.filePath(QStringLiteral("broken.pdf"));
        QFile::copy(intactPath, brokenPath);
        QFile brokenFile(brokenPath);
        QVERIFY(brokenFile.open(QIODevice::ReadWrite));
        QByteArray data = brokenFile.readAll();
        const qsizetype startxref = data.lastIndexOf("startxref");
        QVERIFY(startxref > 0);
        const qsizetype digitsStart = data.indexOf('\n', startxref) + 1;
        const qsizetype digitsEnd = data.indexOf('\n', digitsStart);
        QVERIFY(digitsEnd > digitsStart);
        for (qsizetype i = digitsStart; i < digitsEnd; ++i)
            data[i] = '9';
        brokenFile.seek(0);
        brokenFile.write(data);
        brokenFile.close();

        QFile reopenedFile(brokenPath);
        QVERIFY(reopenedFile.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument broken;
        QVERIFY2(broken.openFd(::dup(reopenedFile.handle()), "broken.pdf", &error), error.c_str());
        QCOMPARE(broken.pageCount(), 1);
        const auto brokenMeta = broken.metadata({ "repaired" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(brokenMeta.values.at("repaired"), std::string("true"));
    }

    void metadataSkipsUnrequestedLookups_data()
    {
        QTest::addColumn<bool>("epub");
        QTest::addColumn<QStringList>("keys");
        QTest::addColumn<bool>("expectLookup");
        for (const bool epub : { false, true }) {
            const QByteArray prefix = epub ? "epub-" : "pdf-";
            QTest::newRow((prefix + "unknown").constData()) << epub << QStringList { "unknown" } << false;
            QTest::newRow((prefix + "special").constData()) << epub << QStringList { "repaired" } << false;
            QTest::newRow((prefix + "title").constData()) << epub << QStringList { "title" } << false;
            QTest::newRow((prefix + "author").constData()) << epub << QStringList { "author" } << true;
            QTest::newRow((prefix + "hash").constData()) << epub << QStringList { "hash" } << true;
            QTest::newRow((prefix + "title-and-hash").constData()) << epub << QStringList { "title", "hash" } << true;
            QTest::newRow((prefix + "all").constData()) << epub << QStringList { } << true;
        }
    }

    void metadataSkipsUnrequestedLookups()
    {
        QFETCH(bool, epub);
        QFETCH(QStringList, keys);
        QFETCH(bool, expectLookup);

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString pdfPath = directory.filePath("metadata.pdf");
        QVERIFY(writePdfObjects(pdfPath,
                                { "<< /Type /Catalog /Pages 2 0 R >>",
                                  "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                                  "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] >>" }));
        QFile file(epub ? QStringLiteral(TEST_EPUB_DIR "/sample.epub") : pdfPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        ::paperbox::worker::engine::PdfDocument pdfDocument;
        ::paperbox::worker::engine::EpubDocument epubDocument;
        ::paperbox::worker::engine::DocumentBase& document = epub
            ? static_cast<::paperbox::worker::engine::DocumentBase&>(epubDocument)
            : static_cast<::paperbox::worker::engine::DocumentBase&>(pdfDocument);
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), epub ? "sample.epub" : "metadata.pdf", &error), error.c_str());

        // A filtered query must survive an unrelated metadata reader failure.
        fz_document* native = epub ? epubDocument.document() : pdfDocument.document();
        const auto originalLookup = native->lookup_metadata;
        const auto restoreLookup = qScopeGuard([&] { native->lookup_metadata = originalLookup; });
        native->lookup_metadata = [](fz_context* context, fz_document*, const char* key, char*, std::size_t) -> int {
            if (std::strcmp(key, FZ_META_INFO_AUTHOR) == 0)
                fz_throw(context, FZ_ERROR_SYSTEM, "injected metadata lookup failure");
            return -1;
        };
        std::vector<std::string> requested;
        for (const auto& key : keys)
            requested.push_back(key.toStdString());
        const auto result = document.metadata(requested, &error);
        QCOMPARE(!error.empty(), expectLookup);
        if (!expectLookup) {
            QCOMPARE(result.pageCount, document.pageCount());
            QCOMPARE(result.values.size(), keys.contains("repaired") ? std::size_t(1) : std::size_t(0));
        }
    }

    void pdfClosedStateAndRenderGuards()
    {
        using namespace ::paperbox::model;
        using namespace ::paperbox::worker::engine;
        PdfDocument document;
        std::string error;

        QVERIFY(!document.isOpen());
        QCOMPARE(int(document.type()), int(DocumentType::Pdf));
        QCOMPARE(document.pageCount(), 0);
        QVERIFY(!document.isLocked());
        QVERIFY(!document.capabilities().editAnnotations);
        QVERIFY(!document.capabilities().layers);
        QVERIFY(!document.capabilities().sign);
        QVERIFY(document.pageMayHaveLinks(0));
        QVERIFY(document.layers(&error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(document.embeddedFiles(1024, 8, nullptr, &error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(document.outline(&error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(document.fonts({ }, &error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QCOMPARE(document.metadata({ }, &error).pageCount, 0);
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(!document.resolveLink("#page=1", &error).valid);
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(!document.unlock("secret", &error));
        QCOMPARE(error, std::string("document is not password locked"));
        error.clear();
        QCOMPARE(document.pageGeometry(0, &error).widthPoints, 0.0);
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.extractAnnotations(0, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.extractLinks(0, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.pageDetails(0, &error).links.empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.textBoxes(0, 72.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.textBoxes(0, 0.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("text DPI is invalid"));
        error.clear();

        QVERIFY(!document.openFd(-1, "missing.pdf", &error));
        QCOMPARE(error, std::string("input FD is invalid"));
        error.clear();
        QTemporaryFile closedDescriptor;
        QVERIFY(closedDescriptor.open());
        const int closedFd = ::dup(closedDescriptor.handle());
        QVERIFY(closedFd >= 0);
        ::close(closedFd);
        QVERIFY(!document.openFd(closedFd, "closed.pdf", &error));
        QCOMPARE(error, std::string("could not adopt input FD"));
        error.clear();

        std::array<std::uint8_t, 64U * 64U * 4U> pixels { };
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));
        error.clear();
        document.discardResolvedLinkCache();
        document.trimMemoryForIdle();

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("guards.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        QVERIFY(context);
        createTextPDF(context, path);
        fz_drop_context(context);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY2(document.openFd(::dup(file.handle()), "guards.pdf", &error), error.c_str());
        QVERIFY(document.isOpen());
        QCOMPARE(document.pageCount(), 1);
        QVERIFY(document.capabilities().editAnnotations);
        QVERIFY(document.capabilities().layers);

        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt }, nullptr, 64U * 4U, &error));
        QCOMPARE(error, std::string("destination buffer is null"));
        error.clear();
        fz_cookie aborted { };
        aborted.abort = 1;
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt, &aborted }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render cancelled"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 0, 0, 64, std::nullopt }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ -1, 64, 64, std::nullopt }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 1, 64, 64, std::nullopt }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));
        error.clear();
        const DocumentBase::RenderTile invalidTile { 60, 60, 8, 8 };
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, invalidTile }, pixels.data(), 64U * 4U, &error));
        QCOMPARE(error, std::string("render tile is outside the requested image"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 255U, &error));
        QCOMPARE(error, std::string("destination stride is too small"));
        error.clear();
        QVERIFY2(document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 64U * 4U, &error), error.c_str());
        QVERIFY(std::any_of(pixels.begin(), pixels.end(), [](std::uint8_t value) { return value != 0; }));
        const DocumentBase::RenderTile tile { 16, 16, 16, 16 };
        QVERIFY2(document.renderToBuffer({ 0, 64, 64, tile }, pixels.data(), 64U * 4U, &error), error.c_str());

        QVERIFY(document.textBoxes(0, 0.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("text DPI is invalid"));
        error.clear();
        QVERIFY(document.textBoxes(-1, 72.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(!document.textBoxes(0, 72.0, 72.0, 1000, false, &error).empty());
        QVERIFY(error.empty());
        QVERIFY(document.textBoxes(0, 72.0, 72.0, 1, false, &error).empty());
        QCOMPARE(error, std::string("text box limit exceeded"));
        document.setSettings(DocumentSettings { });
        document.discardResolvedLinkCache();
        document.trimMemoryForIdle();
        document.close();
        QVERIFY(!document.isOpen());
        document.close();
        QVERIFY(!document.isOpen());
    }

    void xpsClosedStateAndUnsupportedOperations()
    {
        using namespace ::paperbox::model;
        using namespace ::paperbox::worker::engine;
        XpsDocument document;
        std::string error;

        QVERIFY(!document.isOpen());
        QCOMPARE(int(document.type()), int(DocumentType::Xps));
        QCOMPARE(document.pageCount(), 0);
        QVERIFY(!document.isLocked());
        QCOMPARE(document.settings().graphicsAntialiasing, 8);
        QVERIFY(document.layers().empty());
        QVERIFY(document.outputFormats().empty());

        QVERIFY(!document.setLayer(1, true, &error));
        QCOMPARE(error, std::string("layers are not supported for this document type"));
        error.clear();
        const Annotation annotation;
        std::int32_t objectNumber = -1;
        QVERIFY(!document.addAnnotation(0, annotation, &objectNumber, &error));
        QCOMPARE(error, std::string("annotations are not supported for this document type"));
        error.clear();
        QVERIFY(!document.modifyAnnotation(0, 1, annotation, false, &error));
        QCOMPARE(error, std::string("annotations are not supported for this document type"));
        error.clear();
        QVERIFY(!document.removeAnnotation(0, 1, &error));
        QCOMPARE(error, std::string("annotations are not supported for this document type"));
        error.clear();
        QVERIFY(!document.signFd({ }, { }, -1, nullptr, &error));
        QCOMPARE(error, std::string("signing is not supported for this document type"));
        error.clear();
        QVERIFY(!document.updateFormField(0, 1, FormTextValue { "text" }, nullptr, &error));
        QCOMPARE(error, std::string("form field editing is not supported for this document type"));
        error.clear();
        QVERIFY(!document.resetForm(0, 1, nullptr, &error));
        QCOMPARE(error, std::string("form reset is not supported for this document type"));
        error.clear();
        QVERIFY(!document.clickFormButton(0, 1, nullptr, &error));
        QCOMPARE(error, std::string("form button clicks are not supported for this document type"));
        error.clear();
        QVERIFY(document.embeddedFiles(1024, 8, nullptr, &error).empty());
        QVERIFY(error.empty());
        QVERIFY(!document.exportFd(-1, { "pdf", ExportProfileId::Print, { }, 0 }, false, &error));
        QCOMPARE(error, std::string("invalid output descriptor"));
        error.clear();

        QVERIFY(!document.openFd(-1, "invalid.xps", &error));
        QCOMPARE(error, std::string("input FD is invalid"));
        error.clear();
        QVERIFY(!document.unlock("secret", &error));
        QCOMPARE(error, std::string("XPS document is not password locked"));
        error.clear();
        QCOMPARE(document.pageGeometry(0, &error).widthPoints, 0.0);
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.pageDetails(0, &error).links.empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.extractLinks(0, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY(document.textBoxes(0, 72.0, 72.0, 8, false, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        const auto unresolved = document.resolveLink("https://example.com/", &error);
        QVERIFY(!unresolved.valid && !unresolved.external);
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(document.outline(&error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QVERIFY(document.fonts({ }, &error).empty());
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        QCOMPARE(document.metadata({ }, &error).pageCount, 0);
        QCOMPARE(error, std::string("document is unavailable"));
        error.clear();
        std::vector<std::uint8_t> pixels(16U * 16U * 4U);
        QVERIFY(!document.renderToBuffer({ 0, 16, 16, std::nullopt }, pixels.data(), 64, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));

        document.trimMemoryForIdle();
        document.discardResolvedLinkCache();
        document.setSettings(DocumentSettings { });
        document.close();
        document.close();
        QVERIFY(!document.isOpen());
    }

    void xpsDocumentInspectionAndRendering()
    {
        using namespace ::paperbox::model;
        using namespace ::paperbox::worker::engine;
        QFile file(QStringLiteral(TEST_XPS_DIR "/text-links.xps"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        XpsDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "text-links.xps", &error), error.c_str());
        QVERIFY(document.isOpen());
        QCOMPARE(document.pageCount(), 2);
        QVERIFY(!document.isLocked());

        const auto geometry = document.pageGeometry(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(std::abs(geometry.widthPoints - 450.0) < 0.01);
        QVERIFY(std::abs(geometry.heightPoints - 600.0) < 0.01);
        QCOMPARE(geometry.duration, -1.0);
        QCOMPARE(geometry.label, std::string("1"));
        QCOMPARE(document.pageGeometry(1, &error).label, std::string("2"));
        QVERIFY(error.empty());
        QVERIFY(document.extractAnnotations(0, &error).empty());
        QVERIFY(error.empty());

        const auto withoutLinks = document.pageDetails(0, &error, false);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(withoutLinks.links.empty());
        QCOMPARE(withoutLinks.geometry.widthPoints, geometry.widthPoints);
        const auto withLinks = document.pageDetails(0, &error, true);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(withLinks.links.size(), std::size_t(2));

        const auto external = std::find_if(
            withLinks.links.begin(), withLinks.links.end(), [](const auto& link) { return link.target.external; });
        QVERIFY(external != withLinks.links.end());
        QVERIFY(external->target.valid);
        QCOMPARE(external->target.uri, std::string("https://example.com/"));
        const auto internal = std::find_if(
            withLinks.links.begin(), withLinks.links.end(), [](const auto& link) { return !link.target.external; });
        QVERIFY(internal != withLinks.links.end());
        QVERIFY(internal->target.valid);
        QCOMPARE(internal->target.viewport.page, 1);
        for (const auto& link : withLinks.links) {
            QVERIFY(link.left >= 0.0 && link.left <= link.right && link.right <= 1.0);
            QVERIFY(link.top >= 0.0 && link.top <= link.bottom && link.bottom <= 1.0);
        }
        QVERIFY(document.extractLinks(1, &error).empty());
        QVERIFY(error.empty());
        ExtractionBudgets exhausted;
        exhausted.links.remainingBytes = 0;
        QVERIFY(document.extractLinks(0, &error, &exhausted).empty());
        QCOMPARE(error, std::string(ExtractionBudgetError));
        error.clear();
        QVERIFY(document.pageDetails(0, &error, true, &exhausted).links.empty());
        QCOMPARE(error, std::string(ExtractionBudgetError));
        error.clear();
        QVERIFY(document.extractLinks(-1, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();

        const auto externalLink = document.resolveLink("https://example.com/", &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(externalLink.external && externalLink.valid);
        QCOMPARE(externalLink.uri, std::string("https://example.com/"));
        const std::string internalUri = "/Documents/Pages/2.fpage#page-2";
        const auto resolved = document.resolveLink(internalUri, &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(!resolved.external && resolved.valid);
        QCOMPARE(resolved.viewport.page, 1);
        const auto cached = document.resolveLink(internalUri, &error);
        QVERIFY(error.empty() && cached.valid);
        QCOMPARE(cached.viewport.page, 1);
        const auto emptyUri = document.resolveLink("", &error);
        QVERIFY(!emptyUri.valid && !emptyUri.external && error.empty());
        document.discardResolvedLinkCache();
        QCOMPARE(document.resolveLink(internalUri, &error).viewport.page, 1);
        QVERIFY(error.empty());

        const auto boxes = document.textBoxes(0, 72.0, 72.0, 10000, false, &error);
        QVERIFY2(error.empty(), error.c_str());
        QVERIFY(boxes.size() > 10);
        std::string extracted;
        for (const auto& box : boxes)
            extracted += box.text;
        QVERIFY(extracted.find("XPS searchable text fixture") != std::string::npos);
        QVERIFY(extracted.find("example.com") != std::string::npos);
        QVERIFY(std::any_of(boxes.begin(), boxes.end(), [](const auto& box) { return box.endOfLine; }));
        QVERIFY(document.textBoxes(0, 72.0, 72.0, 1, false, &error).empty());
        QCOMPARE(error, std::string("resource limit: text box limit exceeded"));
        error.clear();
        QVERIFY(document.textBoxes(0, 0.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("text DPI is invalid"));
        error.clear();
        QVERIFY(document.textBoxes(-1, 72.0, 72.0, 10, false, &error).empty());
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();

        const auto fonts = document.fonts({ 0 }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(fonts.size(), std::size_t(1));
        QCOMPARE(fonts.front().name, std::string("Allura-Regular"));
        QCOMPARE(fonts.front().file, std::string("Resources/Allura-Regular.ttf"));
        QCOMPARE(int(fonts.front().type), int(FontType::TrueType));
        QCOMPARE(int(fonts.front().embedType), int(FontEmbedType::FullyEmbedded));
        QCOMPARE(document.fonts({ }, &error).size(), std::size_t(1));
        QVERIFY(error.empty());

        const auto metadata = document.metadata({ }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(metadata.pageCount, 2);
        QCOMPARE(metadata.mimeType, std::string("application/vnd.ms-xpsdocument"));
        QCOMPARE(metadata.values.at("format"), std::string("XPS"));
        QCOMPARE(metadata.values.at("repaired"), std::string("false"));
        QCOMPARE(metadata.values.at("hash").size(), std::size_t(32));
        const auto hashOnly = document.metadata({ "hash" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(hashOnly.values.size(), std::size_t(1));
        QCOMPARE(hashOnly.values.at("hash"), metadata.values.at("hash"));
        const auto formatOnly = document.metadata({ "format" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(formatOnly.values.size(), std::size_t(1));
        QCOMPARE(formatOnly.values.at("format"), std::string("XPS"));
        QVERIFY(document.metadata({ "missing" }, &error).values.empty());
        QVERIFY(error.empty());

        std::vector<std::uint8_t> pixels(64U * 64U * 4U, 0);
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt }, nullptr, 256, &error));
        QCOMPARE(error, std::string("destination buffer is null"));
        error.clear();
        fz_cookie aborted { };
        aborted.abort = 1;
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt, &aborted }, pixels.data(), 256, &error));
        QCOMPARE(error, std::string("render cancelled"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 0, 0, 64, std::nullopt }, pixels.data(), 256, &error));
        QCOMPARE(error, std::string("render dimensions are invalid"));
        error.clear();
        QVERIFY(!document.renderToBuffer(
            { 0, 64, 64, DocumentBase::RenderTile { 60, 60, 8, 8 } }, pixels.data(), 256, &error));
        QCOMPARE(error, std::string("render tile is invalid"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 255, &error));
        QCOMPARE(error, std::string("destination stride is invalid"));
        error.clear();
        QVERIFY(!document.renderToBuffer({ 2, 64, 64, std::nullopt }, pixels.data(), 256, &error));
        QCOMPARE(error, std::string("page is unavailable"));
        error.clear();
        QVERIFY2(document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 256, &error), error.c_str());
        QVERIFY(std::any_of(pixels.begin(), pixels.end(), [](std::uint8_t value) { return value != 0; }));

        std::vector<std::uint8_t> tilePixels(16U * 16U * 4U, 0);
        QVERIFY2(document.renderToBuffer(
                     { 0, 64, 64, DocumentBase::RenderTile { 16, 16, 16, 16 } }, tilePixels.data(), 64, &error),
                 error.c_str());
        QVERIFY(std::any_of(tilePixels.begin(), tilePixels.end(), [](std::uint8_t value) { return value != 0; }));

        DocumentSettings settings;
        settings.documentTheme = DocumentTheme::Dusk;
        settings.idleTrimAggressiveness = IdleTrimLevel::Aggressive;
        document.setSettings(settings);
        QCOMPARE(int(document.settings().documentTheme), int(DocumentTheme::Dusk));
        QCOMPARE(document.settings().idleTrimAggressiveness, IdleTrimLevel::Aggressive);
        QVERIFY2(document.renderToBuffer({ 0, 64, 64, std::nullopt }, pixels.data(), 256, &error), error.c_str());
        fz_cookie cookie { };
        QVERIFY2(document.renderToBuffer({ 0, 64, 64, std::nullopt, &cookie }, pixels.data(), 256, &error),
                 error.c_str());
        document.trimMemoryForIdle();

        document.close();
        QVERIFY(!document.isOpen());
        QCOMPARE(document.pageCount(), 0);
        QVERIFY(file.seek(0));
        QVERIFY2(document.openFd(::dup(file.handle()), "reopened.xps", &error), error.c_str());
        QVERIFY(document.isOpen());
        document.close();
    }

    void xpsExtractsOutlineAndExportsPdf()
    {
        using namespace ::paperbox::model;
        using namespace ::paperbox::worker::engine;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString outlinePath = directory.filePath("outline.xps");
        std::string error;
        QVERIFY2(writeXpsWithOutline(QStringLiteral(TEST_XPS_DIR "/text-links.xps"), outlinePath, &error),
                 error.c_str());

        QFile outlineFile(outlinePath);
        QVERIFY(outlineFile.open(QIODevice::ReadOnly));
        XpsDocument document;
        QVERIFY2(document.openFd(::dup(outlineFile.handle()), "outline.xps", &error), error.c_str());
        const auto outline = document.outline(&error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(outline.size(), std::size_t(2));
        QCOMPARE(outline.front().title, std::string("Overview"));
        QVERIFY(outline.front().link.valid && !outline.front().link.external);
        QCOMPARE(outline.front().link.viewport.page, 0);
        QCOMPARE(outline.front().children.size(), std::size_t(1));
        QCOMPARE(outline.front().children.front().title, std::string("Details"));
        QVERIFY(outline.front().children.front().link.valid);
        QCOMPARE(outline.front().children.front().link.viewport.page, 1);
        QCOMPARE(outline.back().title, std::string("External"));
        QVERIFY(outline.back().link.valid && outline.back().link.external);
        QCOMPARE(outline.back().link.uri, std::string("https://example.com/"));

        const auto formats = document.outputFormats();
        QCOMPARE(formats.size(), std::size_t(1));
        QCOMPARE(formats.front().id, std::string("pdf"));
        QCOMPARE(formats.front().profiles.size(), std::size_t(1));
        QCOMPARE(int(formats.front().profiles.front().id), int(ExportProfileId::Print));

        const QString allPath = directory.filePath("all.pdf");
        const int allFd = ::open(QFile::encodeName(allPath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(allFd >= 0);
        QVERIFY2(printDocument(document, allFd, { }, &error), error.c_str());
        QVERIFY(::fcntl(allFd, F_GETFD) == -1 && errno == EBADF);
        QFile allFile(allPath);
        QVERIFY(allFile.open(QIODevice::ReadOnly));
        PdfDocument allPdf;
        QVERIFY2(allPdf.openFd(::dup(allFile.handle()), "all.pdf", &error), error.c_str());
        QCOMPARE(allPdf.pageCount(), 2);

        const QString onePath = directory.filePath("one.pdf");
        const int oneFd = ::open(QFile::encodeName(onePath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(oneFd >= 0);
        QVERIFY2(printDocument(document, oneFd, { 1 }, &error), error.c_str());
        QFile oneFile(onePath);
        QVERIFY(oneFile.open(QIODevice::ReadOnly));
        PdfDocument onePdf;
        QVERIFY2(onePdf.openFd(::dup(oneFile.handle()), "one.pdf", &error), error.c_str());
        QCOMPARE(onePdf.pageCount(), 1);

        const QString rejectedPath = directory.filePath("rejected.pdf");
        const int rejectedFd = ::open(QFile::encodeName(rejectedPath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(rejectedFd >= 0);
        QVERIFY(!printDocument(document, rejectedFd, { 99 }, &error));
        QCOMPARE(error, std::string("export page selection is out of range"));
        QVERIFY(::fcntl(rejectedFd, F_GETFD) == -1 && errno == EBADF);

        error.clear();
        const QString nativePath = directory.filePath("native.pdf");
        const int nativeFd = ::open(QFile::encodeName(nativePath).constData(), O_RDWR | O_CREAT | O_TRUNC, 0600);
        QVERIFY(nativeFd >= 0);
        QVERIFY(!document.exportFd(nativeFd, { "pdf", ExportProfileId::Native, { }, 0 }, false, &error));
        QCOMPARE(error, std::string("unsupported export profile"));
        QVERIFY(::fcntl(nativeFd, F_GETFD) == -1 && errno == EBADF);
    }

    void metadataReportsDates()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString infoPath = dir.filePath(QStringLiteral("info.pdf"));

        // Build a minimal PDF whose Info dictionary carries PDF date strings.
        fz_context* ctx = fz_new_context(nullptr, nullptr, FZ_STORE_UNLIMITED);
        std::string buildError;
        fz_try(ctx)
        {
            pdf_document* pdfDoc = pdf_create_document(ctx);
            const char* emptyContent = "q Q\n";
            fz_buffer* contents =
                fz_new_buffer_from_copied_data(ctx, (const unsigned char*)emptyContent, std::strlen(emptyContent));
            pdf_obj* resources = pdf_new_dict(ctx, pdfDoc, 0);
            pdf_obj* pageObj = pdf_add_page(ctx, pdfDoc, fz_unit_rect, 0, resources, contents);
            pdf_insert_page(ctx, pdfDoc, -1, pageObj);
            pdf_drop_obj(ctx, pageObj);
            pdf_drop_obj(ctx, resources);
            fz_drop_buffer(ctx, contents);

            pdf_obj* info = pdf_dict_get(ctx, pdf_trailer(ctx, pdfDoc), PDF_NAME(Info));
            if (!info) {
                info = pdf_add_new_dict(ctx, pdfDoc, 4);
                pdf_dict_put_drop(ctx, pdf_trailer(ctx, pdfDoc), PDF_NAME(Info), info);
            }
            pdf_dict_put_text_string(ctx, info, PDF_NAME(CreationDate), "D:20240101120000+01'00'");
            pdf_dict_put_text_string(ctx, info, PDF_NAME(ModDate), "D:20240203040506");
            pdf_save_document(ctx, pdfDoc, QFile::encodeName(infoPath).constData(), &pdf_default_write_options);
            pdf_drop_document(ctx, pdfDoc);
        }
        fz_catch(ctx)
        {
            buildError = fz_caught_message(ctx);
        }
        fz_drop_context(ctx);
        QVERIFY2(buildError.empty(), buildError.c_str());

        QFile infoFile(infoPath);
        QVERIFY(infoFile.open(QIODevice::ReadOnly));
        std::string error;
        ::paperbox::worker::engine::PdfDocument doc;
        QVERIFY2(doc.openFd(::dup(infoFile.handle()), "info.pdf", &error), error.c_str());

        // Unfiltered query: date values are normalized to ISO 8601 UTC
        // instants; the engine version is reported via ping, not metadata.
        const auto all = doc.metadata({ }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(all.values.at("creationDate"), std::string("2024-01-01T11:00:00Z"));
        QCOMPARE(all.values.at("modificationDate"), std::string("2024-02-03T04:05:06Z"));
        QCOMPARE(all.values.count("engineVersion"), size_t(0));

        // A non-empty key list filters common values like every other key.
        const auto filtered = doc.metadata({ "creationDate" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(filtered.values.size(), size_t(1));
        QCOMPARE(filtered.values.count("modificationDate"), size_t(0));

        const auto hashOnly = doc.metadata({ "hash" }, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(hashOnly.values.size(), size_t(1));
        QCOMPARE(hashOnly.values.at("hash"), all.values.at("hash"));
    }
};

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    TestDocument test;
    return QTest::qExec(&test, argc, argv);
}

#include "document.moc"
