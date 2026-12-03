// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/djvu/document.hpp"

#include <QFile>
#include <QTest>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <mupdf/fitz.h>

namespace engine = paperbox::worker::engine;
namespace Model = paperbox::model;

class TestDjvu : public QObject {
    Q_OBJECT
  private slots:

    void malformedAnnotations_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<bool>("limited");
        QTest::newRow("malformed-shapes") << QString("malformed-links.djvu") << false;
        QTest::newRow("oversized-url") << QString("oversized-link.djvu") << true;
    }

    void malformedAnnotations()
    {
        QFETCH(QString, fixture);
        QFETCH(bool, limited);
        engine::DjvuDocument document;
        std::string error;
        const auto path = QFile::encodeName(QStringLiteral(TEST_DJVU_DIR) + '/' + fixture);
        QVERIFY(document.openFd(::open(path.constData(), O_RDONLY | O_CLOEXEC), {}, &error));
        const auto links = document.extractLinks(0, &error);
        if (limited) {
            QVERIFY(links.empty());
            QVERIFY(error.find("resource limit") != std::string::npos);
        } else {
            QVERIFY2(error.empty(), error.c_str());
            QCOMPARE(links.size(), 1u);
            QCOMPARE(links[0].target.viewport.page, 1);
        }
    }

    void descriptorOwnership()
    {
        engine::DjvuDocument document;
        for (const auto* name : {"/single.djvu", "/README.md"}) {
            const auto path = QByteArray(TEST_DJVU_DIR) + name;
            const int fd = ::open(path.constData(), O_RDONLY | O_CLOEXEC);
            QVERIFY(fd >= 0);
            const bool opened = document.openFd(fd, {});
            QCOMPARE(opened, QByteArray(name) == "/single.djvu");
            errno = 0;
            QCOMPARE(::fcntl(fd, F_GETFD), -1);
            QCOMPARE(errno, EBADF);
            document.close();
            QVERIFY(!document.isOpen());
            QCOMPARE(document.pageCount(), 0);
        }
    }

    void destinations_data()
    {
        QTest::addColumn<QString>("uri");
        QTest::addColumn<int>("page");
        QTest::newRow("first") << QString("#1") << 0;
        QTest::newRow("second") << QString("#2") << 1;
        QTest::newRow("component-id") << QString("#second.djvu") << 1;
        QTest::newRow("page-title") << QString("#Chapter One") << 1;
        QTest::newRow("escaped-title") << QString("#Chapter%20One") << 1;
        QTest::newRow("viewer-query") << QString("?page=2&zoom=100") << 1;
        QTest::newRow("unknown") << QString("#missing") << -1;
        QTest::newRow("out-of-range") << QString("#3") << -1;
        QTest::newRow("zero") << QString("#0") << -1;
        QTest::newRow("overflow") << QString("#999999999999999999999999") << -1;
        QTest::newRow("bad-escape") << QString("#%zz") << -1;
        QTest::newRow("embedded-null") << QString("#Chapter%00One") << -1;
        QTest::newRow("relative-needs-source") << QString("#+1") << -1;
        QTest::newRow("double-sign") << QString("#+-1") << -1;
        QTest::newRow("sign-only") << QString("#+") << -1;
        QTest::newRow("unsupported-query") << QString("?zoom=100") << -1;
        QTest::newRow("empty-page-query") << QString("?page=") << -1;
        QTest::newRow("double-minus") << QString("#--1") << -1;
    }

    void destinations()
    {
        QFETCH(QString, uri);
        QFETCH(int, page);
        engine::DjvuDocument document;
        std::string error;
        QVERIFY(document.openFd(::open(TEST_DJVU_DIR "/links.djvu", O_RDONLY | O_CLOEXEC), {}, &error));
        const auto link = document.resolveLink(uri.toStdString(), &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(link.valid, page >= 0);
        QVERIFY(!link.external);
        QCOMPARE(link.viewport.page, page);
    }

    void hyperlinks_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::newRow("upright") << QString("links.djvu");
        QTest::newRow("embedded-rotation") << QString("links-rotated.djvu");
    }

    void hyperlinks()
    {
        QFETCH(QString, fixture);
        engine::DjvuDocument document;
        std::string error;
        const auto path = QFile::encodeName(QStringLiteral(TEST_DJVU_DIR) + '/' + fixture);
        QVERIFY(document.openFd(::open(path.constData(), O_RDONLY | O_CLOEXEC), {}, &error));
        const auto links = document.extractLinks(0, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(links.size(), 6u);
        QVERIFY(links[0].target.external);
        QCOMPARE(links[0].target.uri, std::string("https://example.com/book"));
        for (std::size_t i = 1; i < links.size(); ++i) {
            QVERIFY(links[i].target.valid);
            QVERIFY(!links[i].target.external);
            QCOMPARE(links[i].target.viewport.page, 1);
        }
        const auto geometry = document.pageGeometry(0);
        const double width = geometry.widthPoints * 100 / 72;
        const double height = geometry.heightPoints * 100 / 72;
        QCOMPARE(links[0].left, 2 / width);
        QCOMPARE(links[0].right, 12 / width);
        QCOMPARE(links[0].top, std::clamp(1 - 40 / height, 0.0, 1.0));
        QCOMPARE(links[0].bottom, std::clamp(1 - 30 / height, 0.0, 1.0));
        const auto back = document.extractLinks(1, &error);
        QCOMPARE(back.size(), 1u);
        QCOMPARE(back[0].target.viewport.page, 0);
        engine::ExtractionBudgets limited;
        limited.links.remainingBytes = 0;
        QVERIFY(document.extractLinks(0, &error, &limited).empty());
        QVERIFY(error.find("resource limit") != std::string::npos);
        error.clear();
        QVERIFY(document.openFd(::open(TEST_DJVU_DIR "/single.djvu", O_RDONLY | O_CLOEXEC), {}, &error));
        QVERIFY(!document.resolveLink("#Chapter%20One").valid);
        QVERIFY(document.extractLinks(0, &error).empty());
        QVERIFY(error.empty());
    }

    void textSelection_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<int>("rotation");
        QTest::newRow("upright") << QString("text.djvu") << 0;
        QTest::newRow("rotation-90") << QString("text-rotated.djvu") << 1;
        QTest::newRow("rotation-180") << QString("text-rotated-180.djvu") << 2;
        QTest::newRow("rotation-270") << QString("text-rotated-270.djvu") << 3;
    }

    void textSelection()
    {
        QFETCH(QString, fixture);
        QFETCH(int, rotation);
        engine::DjvuDocument document;
        const auto path = QFile::encodeName(QStringLiteral(TEST_DJVU_DIR) + '/' + fixture);
        std::string error;
        QVERIFY(document.openFd(::open(path.constData(), O_RDONLY | O_CLOEXEC), {}, &error));
        const auto boxes = document.textBoxes(0, 100, 100, 100, false, &error);
        QVERIFY2(error.empty(), error.c_str());
        QCOMPARE(boxes.size(), 3u);
        QCOMPARE(boxes[0].text, std::string("Hello "));
        QCOMPARE(boxes[1].text, std::string("café"));
        QCOMPARE(boxes[2].text, std::string("Second line"));
        QVERIFY(boxes[1].endOfLine);
        const std::array<Model::TextBox, 4> expected{
            Model::TextBox{{}, 2, 8, 12, 18, false}, Model::TextBox{{}, 8, 20, 18, 30, false},
            Model::TextBox{{}, 20, 30, 30, 40, false}, Model::TextBox{{}, 30, 2, 40, 12, false}};
        const auto& position = expected[static_cast<std::size_t>(rotation)];
        QCOMPARE(boxes[0].left, position.left);
        QCOMPARE(boxes[0].top, position.top);
        QCOMPARE(boxes[0].right, position.right);
        QCOMPARE(boxes[0].bottom, position.bottom);
        const auto scaled = document.textBoxes(0, 200, 300, 100);
        QCOMPARE(scaled.size(), boxes.size());
        QCOMPARE(scaled[0].left, boxes[0].left * 2);
        QCOMPARE(scaled[0].bottom, boxes[0].bottom * 3);
        error.clear();
        QVERIFY(document.textBoxes(0, 100, 100, 1, false, &error).empty());
        QVERIFY(error.find("resource limit") != std::string::npos);
        error.clear();
        QVERIFY(document.textBoxes(-1, 100, 100, 100, false, &error).empty());
        QVERIFY(!error.empty());
        error.clear();
        QVERIFY(document.textBoxes(0, 0, 100, 100, false, &error).empty());
        QVERIFY(!error.empty());
    }

    void renderGeometryAndColor_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::newRow("rotated") << QString("rotated.djvu") << 48 << 32;
        QTest::newRow("color") << QString("colors.djvu") << 48 << 48;
    }

    void renderGeometryAndColor()
    {
        QFETCH(QString, fixture);
        QFETCH(int, width);
        QFETCH(int, height);
        engine::DjvuDocument document;
        const auto path = QFile::encodeName(QStringLiteral(TEST_DJVU_DIR) + '/' + fixture);
        std::string error;
        QVERIFY2(document.openFd(::open(path.constData(), O_RDONLY | O_CLOEXEC), {}, &error), error.c_str());
        const auto geometry = document.pageGeometry(0);
        QCOMPARE(geometry.widthPoints, width * 72.0 / 100);
        QCOMPARE(geometry.heightPoints, height * 72.0 / 100);

        std::vector<std::uint32_t> pixels(width * height);
        QVERIFY2(document.renderToBuffer({0, width, height}, pixels.data(), width * 4, &error), error.c_str());
        const auto sample = [&](int x, int y) {
            const auto* rgba = reinterpret_cast<const unsigned char*>(&pixels[y * width + x]);
            return std::array{rgba[0], rgba[1], rgba[2], rgba[3]};
        };
        if (width == height) {
            const auto red = sample(5, 24);
            const auto blue = sample(43, 24);
            QVERIFY(red[0] > 200 && red[1] < 40 && red[2] < 40);
            QVERIFY(blue[0] < 40 && blue[1] < 40 && blue[2] > 200);
            QCOMPARE(red[3], 255);
        } else {
            QCOMPARE(sample(1, 31), (std::array<unsigned char, 4>{0, 0, 0, 255}));
            QCOMPARE(sample(47, 1), (std::array<unsigned char, 4>{255, 255, 255, 255}));
        }
    }

    void renderValidation()
    {
        engine::DjvuDocument document;
        QVERIFY(document.openFd(::open(TEST_DJVU_DIR "/single.djvu", O_RDONLY | O_CLOEXEC), {}));
        std::array<std::uint32_t, 16> pixels{};
        fz_cookie cookie{};
        cookie.abort = 1;
        const struct {
            engine::DocumentBase::RenderRequest request;
            std::size_t stride;
        } cases[]{
            {{0, 4, 4, std::nullopt, &cookie}, 16},
            {{0, 4, 4, engine::DocumentBase::RenderTile{3, 0, 2, 4}}, 16},
            {{0, 4, 4}, 4},
            {{-1, 4, 4}, 16},
            {{0, 4, 4}, 17},
        };
        for (const auto& row : cases)
            QVERIFY(!document.renderToBuffer(row.request, pixels.data(), row.stride));
        QVERIFY(std::ranges::all_of(pixels, [](auto value) { return value == 0; }));
    }
};

QTEST_GUILESS_MAIN(TestDjvu)
#include "djvu.moc"
