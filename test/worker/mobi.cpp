// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/document_factory.hpp"
#include "engine/kindle/document.hpp"
#include "engine/mobi/document.hpp"
#include "engine/pdf/document.hpp"

#include "support/export_document.hpp"
#include <QFile>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

using namespace paperbox;

#if TEST_BUNDLED_MOBI_TOC
extern "C" fz_archive* fz_extract_html_from_mobi(fz_context*, fz_buffer*);

namespace {

struct AllocationState {
    std::size_t live = 0;
    std::size_t requests = 0;
    std::size_t failAt = 0;

    bool reject()
    {
        ++requests;
        return failAt && requests >= failAt;
    }

    static void* allocate(void* user, std::size_t size)
    {
        auto& state = *static_cast<AllocationState*>(user);
        if (state.reject())
            return nullptr;
        void* result = std::malloc(size);
        if (result)
            ++state.live;
        return result;
    }

    static void release(void* user, void* pointer)
    {
        if (pointer) {
            --static_cast<AllocationState*>(user)->live;
            std::free(pointer);
        }
    }

    static void* resize(void* user, void* pointer, std::size_t size)
    {
        if (!pointer)
            return allocate(user, size);
        if (!size) {
            release(user, pointer);
            return nullptr;
        }
        if (static_cast<AllocationState*>(user)->reject())
            return nullptr;
        return std::realloc(pointer, size);
    }
};

} // namespace
#endif

class TestMobi : public QObject {
    Q_OBJECT

private slots:

    void testDocumentFactory_data()
    {
        QTest::addColumn<int>("type");
        QTest::addColumn<bool>("supported");
        QTest::newRow("pdf") << int(::paperbox::model::DocumentType::Pdf) << true;
        QTest::newRow("epub") << int(::paperbox::model::DocumentType::Epub) << true;
        QTest::newRow("mobi") << int(::paperbox::model::DocumentType::Mobi) << true;
        QTest::newRow("kindle") << int(::paperbox::model::DocumentType::Kindle) << true;
        QTest::newRow("unknown") << int(::paperbox::model::DocumentType::Unknown) << false;
    }

    void testDocumentFactory()
    {
        QFETCH(int, type);
        QFETCH(bool, supported);
        const auto expected = static_cast<::paperbox::model::DocumentType>(type);
        const auto document = worker::engine::createDocument(expected, worker::engine::constant::DefaultStoreSize);
        QCOMPARE(bool(document), supported);
        if (document) {
            QCOMPARE(document->type(), expected);
            switch (expected) {
            case ::paperbox::model::DocumentType::Pdf:
                QVERIFY(dynamic_cast<worker::engine::PdfDocument*>(document.get()));
                break;
            case ::paperbox::model::DocumentType::Epub:
                QVERIFY(dynamic_cast<worker::engine::EpubDocument*>(document.get()));
                break;
            case ::paperbox::model::DocumentType::Mobi:
                QVERIFY(dynamic_cast<worker::engine::MobiDocument*>(document.get()));
                break;
            case ::paperbox::model::DocumentType::Kindle:
                QVERIFY(dynamic_cast<worker::engine::KindleDocument*>(document.get()));
                break;
            default:
                QFAIL("Unexpected document type");
            }
        }
    }

    void rejectsInvalidAzw3_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<bool>("oversized");
        QTest::newRow("truncated") << QStringLiteral("invalid-truncated.mobi") << false;
        QTest::newRow("encrypted") << QStringLiteral("invalid-encrypted.mobi") << false;
        QTest::newRow("oversized") << QStringLiteral("sample.azw3") << true;
        QTest::newRow("invalid-fd") << QString() << false;
    }

    void rejectsInvalidAzw3()
    {
        QFETCH(QString, fixture);
        QFETCH(bool, oversized);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile file(directory.filePath(QStringLiteral("invalid.azw3")));
        int fd = -1;
        if (!fixture.isEmpty()) {
            QVERIFY(QFile::copy(QStringLiteral(TEST_MOBI_DIR "/") + fixture, file.fileName()));
            QVERIFY(file.open(QIODevice::ReadWrite));
            if (oversized)
                QVERIFY(file.resize(128LL * 1024 * 1024 + 1));
            fd = ::dup(file.handle());
            QVERIFY(fd >= 0);
        }
        worker::engine::KindleDocument document;
        QFile valid(QStringLiteral(TEST_MOBI_DIR "/sample.azw3"));
        QVERIFY(valid.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY2(document.openFd(::dup(valid.handle()), "valid.azw3", &error), error.c_str());
        QVERIFY(!document.openFd(fd, "invalid.azw3", &error));
        QVERIFY(!error.empty());
        QVERIFY(!document.isOpen());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        error.clear();
        QVERIFY2(document.openFd(::dup(valid.handle()), "valid.azw3", &error), error.c_str());
        QVERIFY(document.isOpen());
    }

    void allocationFailures_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::newRow("utf8") << QStringLiteral("toc-uncompressed.mobi");
        QTest::newRow("cp1252") << QStringLiteral("toc-cp1252.mobi");
    }

    void allocationFailures()
    {
#if TEST_BUNDLED_MOBI_TOC
        QFETCH(QString, fixture);
        QFile file(QStringLiteral(TEST_MOBI_DIR "/") + fixture);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        std::size_t allocationCount = 0;
        // First count allocations on success, then fail each allocation and
        // all retries. Each iteration owns a fresh context and source buffer.
        for (std::size_t failAt = 0; failAt <= allocationCount; ++failAt) {
            AllocationState state;
            fz_alloc_context allocator {
                &state, AllocationState::allocate, AllocationState::resize, AllocationState::release
            };
            fz_context* ctx = fz_new_context(&allocator, nullptr, 0);
            QVERIFY(ctx);
            fz_set_error_callback(ctx, [](void*, const char*) { }, nullptr);
            fz_buffer* source = nullptr;
            fz_archive* archive = nullptr;
            int error = 0;
            fz_var(source);
            fz_var(archive);
            fz_var(error);
            fz_var(state);
            fz_try(ctx)
            {
                source = fz_new_buffer_from_copied_data(
                    ctx, reinterpret_cast<const unsigned char*>(bytes.constData()), std::size_t(bytes.size()));
                state.requests = 0;
                state.failAt = failAt;
                archive = fz_extract_html_from_mobi(ctx, source);
            }
            fz_catch(ctx)
            {
                error = fz_caught(ctx);
                fz_ignore_error(ctx);
            }
            const auto requests = state.requests;
            state.failAt = 0;
            fz_drop_archive(ctx, archive);
            fz_drop_buffer(ctx, source);
            fz_drop_context(ctx);
            QCOMPARE(state.live, std::size_t { 0 });
            if (failAt == 0) {
                QCOMPARE(error, 0);
                allocationCount = requests;
                QVERIFY(allocationCount > 0);
            } else {
                QCOMPARE(error, int(FZ_ERROR_SYSTEM));
            }
        }
#else
        QSKIP("Allocation cleanup requires the bundled MuPDF patch");
#endif
    }

    void preservesTargetEncoding_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("after");
        QTest::newRow("style") << QString("toc-raw-style.mobi") << QByteArray("</style><span id=")
                               << QByteArray("/* raw destination */</style>");
        QTest::newRow("script") << QString("toc-raw-script.mobi") << QByteArray("</script><span id=")
                                << QByteArray("raw destination\";</script>");
        QTest::newRow("cp1252") << QString("toc-byte-1252.mobi") << QByteArray()
                                << QString::fromUtf8("\"></span>© byte destination").toUtf8();
    }

    void preservesTargetEncoding()
    {
#if TEST_BUNDLED_MOBI_TOC
        QFETCH(QString, fixture);
        QFETCH(QByteArray, before);
        QFETCH(QByteArray, after);
        QFile file(QStringLiteral(TEST_MOBI_DIR "/") + fixture);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        worker::engine::MobiDocument owner;
        auto* context = owner.context();
        fz_buffer* source = nullptr;
        fz_archive* archive = nullptr;
        fz_buffer* html = nullptr;
        fz_var(source);
        fz_var(archive);
        fz_var(html);
        const auto cleanup = qScopeGuard([&] {
            fz_drop_buffer(context, html);
            fz_drop_archive(context, archive);
            fz_drop_buffer(context, source);
        });
        QByteArray extracted;
        QString error;
        fz_try(context)
        {
            source = fz_new_buffer_from_copied_data(
                context, reinterpret_cast<const unsigned char*>(bytes.constData()), std::size_t(bytes.size()));
            archive = fz_extract_html_from_mobi(context, source);
            html = fz_read_archive_entry(context, archive, "index.html");
            unsigned char* data = nullptr;
            const auto size = fz_buffer_storage(context, html, &data);
            extracted = QByteArray(reinterpret_cast<const char*>(data), qsizetype(size));
        }
        fz_catch(context)
        {
            error = QString::fromUtf8(fz_caught_message(context));
        }
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(extracted.contains(before));
        QVERIFY(extracted.contains(after));
#else
        QSKIP("MOBI targets require the bundled MuPDF patch");
#endif
    }

    void repairsToc_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QStringList>("roots");
        QTest::addColumn<QStringList>("children");
        QTest::newRow("skipped-levels") << QStringLiteral("toc-skipped-levels.mobi") << QStringList { "First", "Third" }
                                        << QStringList { "Detail", "Second" };
        QTest::newRow("comment-offset") << QStringLiteral("toc-comment.mobi") << QStringList { "First" }
                                        << QStringList { };
        QTest::newRow("comment-bang-close")
            << QStringLiteral("toc-comment-bang.mobi") << QStringList { "First" } << QStringList { };
        QTest::newRow("raw-style") << QStringLiteral("toc-raw-style.mobi") << QStringList { "First" }
                                   << QStringList { };
        QTest::newRow("raw-script") << QStringLiteral("toc-raw-script.mobi") << QStringList { "First" }
                                    << QStringList { };
        QTest::newRow("single-byte-target")
            << QStringLiteral("toc-byte-1252.mobi") << QStringList { "First" } << QStringList { };
    }

    void repairsToc()
    {
        if (!TEST_BUNDLED_MOBI_TOC)
            QSKIP("TOC repair requires the bundled MuPDF patch");
        QFETCH(QString, fixture);
        QFETCH(QStringList, roots);
        QFETCH(QStringList, children);
        QFile file(QStringLiteral(TEST_MOBI_DIR "/") + fixture);
        QVERIFY(file.open(QIODevice::ReadOnly));
        worker::engine::MobiDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "toc.mobi", &error), error.c_str());
        const auto outline = document.outline(&error);
        QCOMPARE(outline.size(), std::size_t(roots.size()));
        for (std::size_t i = 0; i < outline.size(); ++i) {
            QCOMPARE(QString::fromStdString(outline[i].title), roots.at(qsizetype(i)));
            QVERIFY(outline[i].link.valid);
            QCOMPARE(outline[i].children.size(), i == 0 ? std::size_t(children.size()) : std::size_t { 0 });
        }
        for (std::size_t i = 0; i < outline.front().children.size(); ++i) {
            const auto& child = outline.front().children[i];
            QCOMPARE(QString::fromStdString(child.title), children.at(qsizetype(i)));
            QVERIFY(child.link.valid);
            QVERIFY(child.children.empty());
        }
        QVERIFY2(error.empty(), error.c_str());
    }

    void opensLegacyMobi_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::newRow("uncompressed") << QStringLiteral("legacy-uncompressed.mobi");
        QTest::newRow("palmdoc") << QStringLiteral("legacy-palmdoc.mobi");
        QTest::newRow("utf8") << QStringLiteral("basic-utf8.mobi");
        QTest::newRow("version7") << QStringLiteral("basic-version7.mobi");
    }

    void opensLegacyMobi()
    {
        QFETCH(QString, fixture);
        const QString path = QStringLiteral(TEST_MOBI_DIR "/") + fixture;
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.seek(0));

        worker::engine::MobiDocument document;
        ::paperbox::model::DocumentSettings settings;
        settings.epub.pageSize = ::paperbox::model::EpubPageSize::Letter;
        settings.epub.fontSize = 14;
        document.setSettings(settings);
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "misnamed.pdf", &error), error.c_str());
        QVERIFY(document.pageCount() > 0);
        QVERIFY(!document.isLocked());
        QCOMPARE(document.metadata({ }, &error).mimeType,
                 ::paperbox::model::documentTypeToMime(::paperbox::model::DocumentType::Mobi));
        const auto geometry = document.pageGeometry(0, &error);
        QVERIFY(geometry.widthPoints > 600);
        QVERIFY(!document.textBoxes(0, 72, 72, 10000, true, &error).empty());
        const auto outline = document.outline(&error);
        QCOMPARE(outline.size(), std::size_t { 1 });
        QCOMPARE(outline.front().title, std::string("Legacy MOBI"));
        QVERIFY(outline.front().link.valid);
        QCOMPARE(outline.front().link.viewport.page, 0);
        const auto links = document.extractLinks(0, &error);
        QVERIFY(std::any_of(links.begin(), links.end(), [](const auto& link) {
            return link.target.external && link.target.uri == "https://example.org/";
        }));
        std::vector<std::uint8_t> pixels(320U * 240U * 4U);
        const worker::engine::DocumentBase::RenderRequest request { 0, 320, 240, std::nullopt };
        QVERIFY2(document.renderToBuffer(request, pixels.data(), 320U * 4U, &error), error.c_str());
        QVERIFY2(error.empty(), error.c_str());
    }

    void readsExplicitToc_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<int>("fontSize");
        QTest::newRow("uncompressed") << QStringLiteral("toc-uncompressed.mobi") << 11;
        QTest::newRow("palmdoc") << QStringLiteral("toc-palmdoc.mobi") << 11;
        QTest::newRow("guide-at-first-link") << QStringLiteral("toc-link-start.mobi") << 11;
        QTest::newRow("cp1252-byte-offsets") << QStringLiteral("toc-cp1252.mobi") << 11;
        QTest::newRow("larger-font") << QStringLiteral("toc-palmdoc.mobi") << 18;
    }

    void readsExplicitToc()
    {
        if (!TEST_BUNDLED_MOBI_TOC)
            QSKIP("Explicit MOBI TOC requires the bundled MuPDF patch");
        QFETCH(QString, fixture);
        QFETCH(int, fontSize);
        QFile file(QStringLiteral(TEST_MOBI_DIR "/") + fixture);
        QVERIFY(file.open(QIODevice::ReadOnly));
        worker::engine::MobiDocument document;
        ::paperbox::model::DocumentSettings settings;
        settings.epub.fontSize = fontSize;
        document.setSettings(settings);
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "toc.mobi", &error), error.c_str());
        const auto outline = document.outline(&error);
        QCOMPARE(outline.size(), std::size_t { 2 });
        QCOMPARE(outline[0].title, std::string("First café"));
        QCOMPARE(outline[0].children.size(), std::size_t { 1 });
        QCOMPARE(outline[0].children[0].title, std::string("Detail"));
        QCOMPARE(outline[1].title, std::string("Second"));
        const std::array<const ::paperbox::model::OutlineNode*, 3> entries { &outline[0],
                                                                             &outline[0].children[0],
                                                                             &outline[1] };
        const std::array<std::string, 3> expectedText { "First", "Detail", "Second" };
        int previousPage = -1;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& link = entries[i]->link;
            QVERIFY(link.valid);
            QVERIFY(!link.external);
            QVERIFY(link.viewport.page > previousPage);
            previousPage = link.viewport.page;
            std::string text;
            for (const auto& box : document.textBoxes(link.viewport.page, 72, 72, 10000, true, &error))
                text += box.text;
            QVERIFY2(text.find(expectedText[i]) != std::string::npos, text.c_str());
        }
        bool foundInternalLink = false;
        for (int page = 0; page < document.pageCount(); ++page) {
            const auto links = document.extractLinks(page, &error);
            foundInternalLink |= std::any_of(links.begin(), links.end(), [&](const auto& link) {
                return link.target.valid && !link.target.external
                    && link.target.viewport.page == outline[0].link.viewport.page;
            });
        }
        QVERIFY(foundInternalLink);
        QVERIFY2(error.empty(), error.c_str());
    }

    void ignoresInvalidTocGuide_data()
    {
        QTest::addColumn<QByteArray>("position");
        QTest::newRow("overflow") << QByteArray("9999999999");
        QTest::newRow("outside-text") << QByteArray("0000999999");
        QTest::newRow("negative") << QByteArray("-000000001");
        QTest::newRow("nondigit") << QByteArray("000000000x");
    }

    void ignoresInvalidTocGuide()
    {
        if (!TEST_BUNDLED_MOBI_TOC)
            QSKIP("Explicit MOBI TOC requires the bundled MuPDF patch");
        QFETCH(QByteArray, position);
        QFile source(QStringLiteral(TEST_MOBI_DIR "/toc-uncompressed.mobi"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QByteArray bytes = source.readAll();
        const auto marker = bytes.indexOf("type=\"toc\" filepos=\"");
        QVERIFY(marker >= 0);
        bytes.replace(marker + QByteArray("type=\"toc\" filepos=\"").size(), 10, position);
        QTemporaryDir directory;
        QFile file(directory.filePath(QStringLiteral("invalid-guide.mobi")));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QCOMPARE(file.write(bytes), bytes.size());
        QVERIFY(file.flush());
        worker::engine::MobiDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(file.handle()), "invalid-guide.mobi", &error), error.c_str());
        QVERIFY(document.outline(&error).empty());
        QVERIFY(document.pageCount() > 0);
        QVERIFY2(error.empty(), error.c_str());
    }

    void exportsKindleHtml()
    {
        QFile source(QStringLiteral(TEST_MOBI_DIR "/sample.azw3"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        worker::engine::KindleDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "sample.azw3", &error), error.c_str());

        QTemporaryFile output;
        QVERIFY(output.open());
        QVERIFY2(exportConverted(document, ::dup(output.handle()), "html", &error), error.c_str());
        QVERIFY(output.seek(0));
        const QByteArray html = output.readAll();
        QVERIFY2(html.startsWith("<!DOCTYPE html>"), html.constData());
        QVERIFY2(html.contains("<title>Test EPUB</title>"), html.constData());
        QVERIFY2(html.contains("Hello EPUB World"), html.constData());
        QVERIFY2(!html.contains("kindle:flow"), html.constData());
    }

    void exportsKindleEpub()
    {
        QFile source(QStringLiteral(TEST_MOBI_DIR "/sample.azw3"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        worker::engine::KindleDocument document;
        std::string error;
        QVERIFY2(document.openFd(::dup(source.handle()), "sample.azw3", &error), error.c_str());

        QTemporaryFile output;
        QVERIFY(output.open());
        QVERIFY2(exportConverted(document, ::dup(output.handle()), "epub", &error), error.c_str());
        QVERIFY(output.seek(0));
        QCOMPARE(output.read(4), QByteArray::fromHex("504b0304"));
    }

    void rejectsUnsupportedMobi_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<std::string>("expectedError");
        for (const auto* name : { "magic", "truncated" })
            QTest::newRow(name) << QStringLiteral("invalid-%1.mobi").arg(QLatin1String(name))
                                << std::string("invalid legacy MOBI header");
        for (const auto* name : { "record-count", "record-offset", "record-order", "short-record" })
            QTest::newRow(name) << QStringLiteral("invalid-%1.mobi").arg(QLatin1String(name))
                                << std::string("invalid MOBI record table");
        for (const auto* name : { "record-magic", "truncated-record" })
            QTest::newRow(name) << QStringLiteral("invalid-%1.mobi").arg(QLatin1String(name))
                                << std::string("invalid legacy MOBI record header");
        QTest::newRow("compression")
            << QStringLiteral("invalid-compression.mobi")
            << std::string("unsupported MOBI compression; only uncompressed and PalmDOC are supported");
        QTest::newRow("encrypted") << QStringLiteral("invalid-encrypted.mobi")
                                   << std::string("encrypted MOBI documents are not supported");
        QTest::newRow("kf8") << QStringLiteral("invalid-kf8.mobi")
                             << std::string("only legacy MOBI documents are supported");
    }

    void rejectsUnsupportedMobi()
    {
        QFETCH(QString, fixture);
        QFETCH(std::string, expectedError);
        QFile file(QStringLiteral(TEST_MOBI_DIR "/") + fixture);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const int fd = ::dup(file.handle());
        QVERIFY(fd >= 0);
        worker::engine::MobiDocument document;
        QFile valid(QStringLiteral(TEST_MOBI_DIR "/legacy-uncompressed.mobi"));
        QVERIFY(valid.open(QIODevice::ReadOnly));
        std::string error;
        QVERIFY2(document.openFd(::dup(valid.handle()), "valid.mobi", &error), error.c_str());
        QVERIFY(!document.openFd(fd, "invalid.mobi", &error));
        QCOMPARE(error, expectedError);
        QVERIFY(!document.isOpen());
        QVERIFY(::fcntl(fd, F_GETFD) == -1 && errno == EBADF);
        error.clear();
        QVERIFY2(document.openFd(::dup(valid.handle()), "valid.mobi", &error), error.c_str());
        QVERIFY(document.isOpen());
    }
};

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    TestMobi test;
    return QTest::qExec(&test, argc, argv);
}

#include "mobi.moc"
