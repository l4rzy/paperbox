#include "engine/mupdf_helpers.hpp"
#include "engine/signer.hpp"
#include "internal/model/validation_helpers.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/limits.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/validation.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "runtime/command_service.hpp"
#include "runtime/render_budget.hpp"
#include "support/export_document.hpp"
#include "support/genpdf.hpp"
#include <QBuffer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <mupdf/fitz/version.h>
#include <paperbox/model/geometry.hpp>
#include <paperbox/model/types.hpp>
#include <unistd.h>

namespace {

int failStreamRead(fz_context* context, fz_stream*, std::size_t)
{
    fz_throw(context, FZ_ERROR_SYSTEM, "injected stream read failure");
}

struct FailingFitzAllocator {
    fz_alloc_context original;
    unsigned failAt;
    unsigned calls = 0;

    bool reject() { return ++calls >= failAt && failAt != 0; }

    static void* allocate(void* user, std::size_t size)
    {
        auto& state = *static_cast<FailingFitzAllocator*>(user);
        return state.reject() ? nullptr : state.original.malloc(state.original.user, size);
    }

    static void* resize(void* user, void* pointer, std::size_t size)
    {
        auto& state = *static_cast<FailingFitzAllocator*>(user);
        return state.reject() ? nullptr : state.original.realloc(state.original.user, pointer, size);
    }

    static void release(void* user, void* pointer)
    {
        auto& state = *static_cast<FailingFitzAllocator*>(user);
        state.original.free(state.original.user, pointer);
    }
};

} // namespace

class TestNativeWorkerTypes : public QObject {
    Q_OBJECT
private slots:

    void nonFiniteValidation_data()
    {
        QTest::addColumn<double>("value");
        QTest::newRow("nan") << std::numeric_limits<double>::quiet_NaN();
        QTest::newRow("positive-infinity") << std::numeric_limits<double>::infinity();
        QTest::newRow("negative-infinity") << -std::numeric_limits<double>::infinity();
    }

    void nonFiniteValidation()
    {
        QFETCH(double, value);
        QVERIFY(!::paperbox::model::isValidDpi(value, 72));
        QVERIFY(!::paperbox::model::isValidDpi(72, value));
        QVERIFY(!::paperbox::model::isValidOcrDpi(static_cast<float>(value)));
        for (const ::paperbox::model::NormalizedRect& rect : { ::paperbox::model::NormalizedRect { value, 0, 1, 1 },
                                                               { 0, value, 1, 1 },
                                                               { 0, 0, value, 1 },
                                                               { 0, 0, 1, value } })
            QVERIFY(!::paperbox::model::isValidNormalizedRect(rect));
    }

    void signingStreamErrors_data()
    {
        QTest::addColumn<bool>("readError");
        QTest::newRow("complete") << false;
        QTest::newRow("error-after-prefix") << true;
    }

    void signingStreamErrors()
    {
        QFETCH(bool, readError);
        auto* context = fz_new_context(nullptr, nullptr, 0);
        QVERIFY(context);
        auto* stream = fz_open_memory(context, reinterpret_cast<const unsigned char*>("abc"), 3);
        if (readError)
            stream->next = failStreamRead;
        unsigned callbackCount = 0;
        std::array<std::uint8_t, 32> digest { };
        auto* signer = ::paperbox::worker::engine::createSigner("test", "Test", [&](const auto& hash, const auto&) {
            ++callbackCount;
            digest = hash;
            return ::paperbox::CmsResult { ::paperbox::model::SigningResult::Success, { }, { 1, 2, 3 } };
        });
        unsigned char output[3] { };
        const int written = signer->create_digest(context, signer, stream, output, sizeof(output));
        pdf_drop_signer(context, signer);
        fz_drop_stream(context, stream);
        fz_drop_context(context);
        QCOMPARE(written, readError ? 0 : 3);
        QCOMPARE(callbackCount, readError ? 0u : 1u);
        if (!readError)
            QCOMPARE(QByteArray(reinterpret_cast<const char*>(digest.data()), digest.size()).toHex(),
                     QByteArray("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }

    void outputFileOwnership_data()
    {
        QTest::addColumn<unsigned>("failAt");
        QTest::newRow("success") << 0u;
        QTest::newRow("output-allocation-fails") << 1u;
        QTest::newRow("buffer-allocation-fails") << 2u;
    }

    void outputFileOwnership()
    {
        QFETCH(unsigned, failAt);
        auto* context = fz_new_context(nullptr, nullptr, 0);
        QVERIFY(context);
        FILE* volatile file = ::tmpfile();
        QVERIFY(file);
        const int fd = ::fileno(file);
        const auto state = std::make_unique<FailingFitzAllocator>(context->alloc, failAt);
        context->alloc = {
            state.get(), FailingFitzAllocator::allocate, FailingFitzAllocator::resize, FailingFitzAllocator::release
        };
        fz_output* volatile output = nullptr;
        volatile bool failed = false;
        fz_try(context)
        {
            output = ::paperbox::worker::engine::takeOutputFile(context, file);
            fz_close_output(context, output);
        }
        fz_always(context)
        {
            fz_drop_output(context, output);
            context->alloc = state->original;
        }
        fz_catch(context)
        {
            failed = true;
            fz_ignore_error(context);
        }
        fz_drop_context(context);
        QVERIFY(file == nullptr);
        QVERIFY(::fcntl(fd, F_GETFD) == -1);
        QCOMPARE(static_cast<bool>(failed), failAt != 0);
    }

    void pingCompatibilityRoundTrip_data()
    {
        QTest::addColumn<bool>("systemMuPdf");
        QTest::newRow("bundled") << false;
        QTest::newRow("system") << true;
    }

    void pingCompatibilityRoundTrip()
    {
        QFETCH(bool, systemMuPdf);
        using namespace paperbox;
        const ::paperbox::internal::protocol::RequestMessage input {
            5, ::paperbox::internal::protocol::PingRequest { "0.2.3" }
        };
        std::string error;
        const auto requestBytes = ::paperbox::internal::ipc::zpp_codec::encode(input, &error);
        QVERIFY(requestBytes);
        ::paperbox::internal::protocol::RequestMessage decodedRequest;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*requestBytes, &decodedRequest, &error));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingRequest>(decodedRequest.payload).compat,
                 std::string("0.2.3"));

        const ::paperbox::internal::protocol::ResponseMessage response {
            5,
            ::paperbox::internal::protocol::PingResponse {
                std::string(::paperbox::internal::ipc::COMPAT), 123, { }, "1.26.0", systemMuPdf },
            std::nullopt
        };
        const auto responseBytes = ::paperbox::internal::ipc::zpp_codec::encode(response, &error);
        QVERIFY(responseBytes);
        ::paperbox::internal::protocol::ResponseMessage decodedResponse;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*responseBytes, &decodedResponse, &error));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingResponse>(decodedResponse.payload).compat,
                 std::string(::paperbox::internal::ipc::COMPAT));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingResponse>(decodedResponse.payload).engineVersion,
                 std::string("1.26.0"));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingResponse>(decodedResponse.payload).systemMuPdf,
                 systemMuPdf);
    }

    void typedRequestRoundTrip()
    {
        using namespace paperbox;
        ::paperbox::internal::protocol::RequestMessage input {
            42,
            ::paperbox::internal::protocol::RenderRequest {
                2, 640, 480, ::paperbox::model::RenderTile { 4, 5, 100, 120 } }
        };
        std::string error;
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(input, &error);
        QVERIFY(encoded);
        ::paperbox::internal::protocol::RequestMessage output;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &output, &error));
        QCOMPARE(output.id, std::uint64_t(42));
        const auto* render = std::get_if<::paperbox::internal::protocol::RenderRequest>(&output.payload);
        QVERIFY(render);
        QCOMPARE(render->tile->width, 100);

        const ::paperbox::internal::protocol::RequestMessage release {
            43, ::paperbox::internal::protocol::ReleaseFrameSlotRequest { 7, 11 }
        };
        const auto releaseBytes = ::paperbox::internal::ipc::zpp_codec::encode(release, &error);
        QVERIFY(releaseBytes);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*releaseBytes, &output, &error));
        const auto* decodedRelease =
            std::get_if<::paperbox::internal::protocol::ReleaseFrameSlotRequest>(&output.payload);
        QVERIFY(decodedRelease);
        QCOMPARE(decodedRelease->slotId, std::uint64_t(7));
        QCOMPARE(decodedRelease->leaseId, std::uint64_t(11));

        const ::paperbox::internal::protocol::RequestMessage cancel {
            44, ::paperbox::internal::protocol::CancelOcrJobsRequest { }
        };
        const auto cancelBytes = ::paperbox::internal::ipc::zpp_codec::encode(cancel, &error);
        QVERIFY(cancelBytes);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*cancelBytes, &output, &error));
        QVERIFY(std::holds_alternative<::paperbox::internal::protocol::CancelOcrJobsRequest>(output.payload));

        const ::paperbox::internal::protocol::RequestMessage ocr {
            45, ::paperbox::internal::protocol::OcrPageRequest { { 17 }, 3, 225, "eng" }
        };
        const auto ocrBytes = ::paperbox::internal::ipc::zpp_codec::encode(ocr, &error);
        QVERIFY(ocrBytes);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*ocrBytes, &output, &error));
        const auto* decodedOcr = std::get_if<::paperbox::internal::protocol::OcrPageRequest>(&output.payload);
        QVERIFY(decodedOcr);
        QCOMPARE(decodedOcr->file.transferId, std::uint64_t(17));
        QCOMPARE(decodedOcr->page, 3);
    }

    void exportProfilesRoundTrip_data()
    {
        using paperbox::model::ExportProfileId;
        QTest::addColumn<ExportProfileId>("profile");
        QTest::newRow("native") << ExportProfileId::Native;
        QTest::newRow("print") << ExportProfileId::Print;
        QTest::newRow("flattened") << ExportProfileId::Flattened;
        QTest::newRow("with-references") << ExportProfileId::WithReferences;
        QTest::newRow("source-with-references") << ExportProfileId::SourceWithReferences;
        QTest::newRow("converted") << ExportProfileId::Converted;
    }

    void exportProfilesRoundTrip()
    {
        using paperbox::model::ExportProfileId;
        QFETCH(ExportProfileId, profile);
        const ::paperbox::internal::protocol::RequestMessage request {
            48, ::paperbox::internal::protocol::ExportRequest { { 19 }, { }, { "pdf", profile, { 2, 0 }, 0 }, false }
        };
        std::string error;
        const auto encoded = paperbox::internal::ipc::zpp_codec::encode(request, &error);
        QVERIFY2(encoded, error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
        const auto* result = std::get_if<::paperbox::internal::protocol::ExportRequest>(&decoded.payload);
        QVERIFY(result);
        QCOMPARE(result->output.transferId, std::uint64_t(19));
        QCOMPARE(result->options.pages, std::vector<std::int32_t>({ 2, 0 }));
        QCOMPARE(result->options.profileId, profile);
    }

    void documentSettingsRoundTrip()
    {
        using namespace paperbox;
        for (const auto pageSize : { ::paperbox::model::EpubPageSize::B5,
                                     ::paperbox::model::EpubPageSize::A5,
                                     ::paperbox::model::EpubPageSize::SixByNine,
                                     ::paperbox::model::EpubPageSize::Letter,
                                     ::paperbox::model::EpubPageSize::A3 }) {
            ::paperbox::model::DocumentSettings settings;
            settings.graphicsAntialiasing = 4;
            settings.textAntialiasing = 6;
            settings.imageQuality = 2;
            settings.interpolateImages = false;
            settings.memoryCacheBytes = 128ULL * 1024ULL * 1024ULL;
            settings.idleTrimAggressiveness = ::paperbox::model::IdleTrimLevel::Aggressive;
            settings.documentTheme = ::paperbox::model::DocumentTheme::Dark;
            settings.epub.fontSize = 17;
            settings.epub.pageSize = pageSize;
            settings.epub.fontFamily =
                static_cast<::paperbox::model::EpubFontFamily>(static_cast<std::uint8_t>(pageSize));
            settings.epub.customCssBase64 = "Ym9keSB7IGNvbG9yOiByZWQ7IH0=";
            std::string error;
            const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(
                ::paperbox::internal::protocol::RequestMessage {
                    45, ::paperbox::internal::protocol::SettingsRequest { settings } },
                &error);
            QVERIFY(encoded);
            ::paperbox::internal::protocol::RequestMessage decoded;
            QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error));
            const auto& output = std::get<::paperbox::internal::protocol::SettingsRequest>(decoded.payload).settings;
            QCOMPARE(output.graphicsAntialiasing, 4);
            QCOMPARE(output.documentTheme, ::paperbox::model::DocumentTheme::Dark);
            QCOMPARE(output.memoryCacheBytes, 128ULL * 1024ULL * 1024ULL);
            QCOMPARE(output.idleTrimAggressiveness, ::paperbox::model::IdleTrimLevel::Aggressive);
            QCOMPARE(output.epub.fontSize, 17);
            QCOMPARE(output.epub.pageSize, pageSize);
            QCOMPARE(output.epub.fontFamily, settings.epub.fontFamily);
            QCOMPARE(output.epub.customCssBase64, settings.epub.customCssBase64);
        }

        ::paperbox::model::DocumentSettings invalid;
        invalid.epub.fontSize = 99;
        invalid.epub.pageSize = static_cast<::paperbox::model::EpubPageSize>(255);
        invalid.epub.fontFamily = static_cast<::paperbox::model::EpubFontFamily>(255);
        std::string error;
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage {
                46, ::paperbox::internal::protocol::SettingsRequest { invalid } },
            &error);
        QVERIFY(encoded);
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error));
        const auto& output = std::get<::paperbox::internal::protocol::SettingsRequest>(decoded.payload).settings;
        QCOMPARE(output.epub.fontSize, invalid.epub.fontSize);
        QCOMPARE(output.epub.pageSize, invalid.epub.pageSize);
        QCOMPARE(output.epub.fontFamily, invalid.epub.fontFamily);

        invalid.epub.customCssBase64 = std::string(::paperbox::limit::MaxEpubCustomCssBase64Bytes + 1, 'A');
        const auto oversized = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage {
                47, ::paperbox::internal::protocol::SettingsRequest { invalid } },
            &error);
        QVERIFY(oversized);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*oversized, &decoded, &error));
    }

    void typedResponseNotificationRoundTrip()
    {
        using namespace paperbox;
        ::paperbox::internal::protocol::ResponseMessage response { 7,
                                                                   ::paperbox::internal::protocol::OcrResponse {
                                                                       { ::paperbox::model::OcrStatus::Success,
                                                                         { { "ok", 0, 0, 1, 1, true } } } },
                                                                   std::nullopt };
        std::string error;
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(response, &error);
        QVERIFY(bytes);
        ::paperbox::internal::protocol::ResponseMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error));
        QCOMPARE(std::get<::paperbox::internal::protocol::OcrResponse>(decoded.payload).result.boxes.front().text,
                 std::string("ok"));

        const ::paperbox::internal::protocol::ResponseMessage renderResponse {
            8,
            ::paperbox::internal::protocol::RenderResponse {
                { 13, 2, 5, 320, 240, 1280, ::paperbox::internal::protocol::PixelFormatRgba8888 }, std::nullopt },
            std::nullopt
        };
        const auto renderBytes = ::paperbox::internal::ipc::zpp_codec::encode(renderResponse, &error);
        QVERIFY(renderBytes);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*renderBytes, &decoded, &error));
        const auto& frame = std::get<::paperbox::internal::protocol::RenderResponse>(decoded.payload).frame;
        QCOMPARE(frame.transferId, std::uint64_t(13));
        QCOMPARE(frame.slotId, std::uint64_t(2));
        QCOMPARE(frame.leaseId, std::uint64_t(5));

        ::paperbox::internal::protocol::NotificationMessage notification { ::paperbox::internal::protocol::SignInput {
            3, "nonce", { "cert", { 0, 1, 255 } } } };
        const auto notificationBytes = ::paperbox::internal::ipc::zpp_codec::encode(notification, &error);
        QVERIFY(notificationBytes);
        ::paperbox::internal::protocol::NotificationMessage notificationDecoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*notificationBytes, &notificationDecoded, &error));
        QCOMPARE(std::get<::paperbox::internal::protocol::SignInput>(notificationDecoded.payload).input.digest[2],
                 std::uint8_t(255));
    }

    void typedOpenResponseRoundTrip()
    {
        using namespace paperbox;
        const ::paperbox::internal::protocol::RequestMessage request {
            7,
            ::paperbox::internal::protocol::OpenRequest {
                { 12 }, "sample.epub", { }, ::paperbox::model::DocumentType::Epub, { 3, 4 } }
        };
        std::string error;
        const auto requestBytes = ::paperbox::internal::ipc::zpp_codec::encode(request, &error);
        QVERIFY(requestBytes);
        ::paperbox::internal::protocol::RequestMessage decodedRequest;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*requestBytes, &decodedRequest, &error));
        QCOMPARE(std::get<::paperbox::internal::protocol::OpenRequest>(decodedRequest.payload).epubAccelerator,
                 std::vector<std::uint8_t>({ 3, 4 }));

        ::paperbox::model::PageInfo page;
        page.number = 0;
        page.geometry = { 612, 792, 1.5, { } };
        ::paperbox::internal::protocol::ResponseMessage response {
            8, ::paperbox::internal::protocol::OpenResponse { { page }, 0, { 1, 2 } }, std::nullopt
        };
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(response, &error);
        QVERIFY(bytes);
        ::paperbox::internal::protocol::ResponseMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error));
        const auto& output = std::get<::paperbox::internal::protocol::OpenResponse>(decoded.payload);
        QCOMPARE(output.pages.size(), size_t(1));
        QCOMPARE(output.pages.front().geometry.duration, 1.5);
        QCOMPARE(output.epubAccelerator, std::vector<std::uint8_t>({ 1, 2 }));
    }

    void renderLinksRoundTrip_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("not-requested") << 0;
        QTest::newRow("empty") << 1;
        QTest::newRow("named") << 2;
        QTest::newRow("failed") << 3;
        QTest::newRow("nonfinite") << 4;
        QTest::newRow("oversized-uri") << 5;
    }

    void renderLinksRoundTrip()
    {
        QFETCH(int, kind);
        using namespace paperbox;
        ::paperbox::internal::protocol::RenderRequest request { 0, 100, 100, std::nullopt, 0, kind != 0, 12 };
        const auto requestBytes =
            ::paperbox::internal::ipc::zpp_codec::encode(::paperbox::internal::protocol::RequestMessage { 1, request });
        QVERIFY(requestBytes);
        ::paperbox::internal::protocol::RequestMessage requestDecoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*requestBytes, &requestDecoded));
        const auto& received = std::get<::paperbox::internal::protocol::RenderRequest>(requestDecoded.payload);
        QCOMPARE(received.includeLinks, kind != 0);
        QCOMPARE(received.generation, 12u);
        request.generation = 0;
        QCOMPARE(::paperbox::internal::protocol::isValidRenderRequest(request), kind == 0);
        ::paperbox::internal::protocol::RenderResponse render { { }, std::nullopt };
        if (kind) {
            render.links = ::paperbox::model::RenderLinks { 12, { }, { } };
            if (kind == 3)
                render.links->error = "resource limit: page links";
            if (kind == 2 || kind >= 4) {
                ::paperbox::model::Link link;
                link.target.uri = "chapter.xhtml#anchor";
                if (kind == 4)
                    link.left = std::numeric_limits<double>::quiet_NaN();
                if (kind == 5)
                    link.target.uri.assign(65537, 'x');
                render.links->links.push_back(link);
            }
        }
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::ResponseMessage { 1, render, std::nullopt });
        QVERIFY(bytes);
        ::paperbox::internal::protocol::ResponseMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded));
        const auto& result = std::get<::paperbox::internal::protocol::RenderResponse>(decoded.payload);
        QCOMPARE(result.links.has_value(), kind != 0);
        if (kind) {
            QCOMPARE(::paperbox::model::isValidRenderLinks(*result.links), kind < 4);
            QCOMPARE(result.links->generation, 12u);
            QCOMPARE(result.links->error, render.links->error);
        }
    }

    void resolveLinkValidation_data()
    {
        QTest::addColumn<QString>("uri");
        QTest::addColumn<quint64>("generation");
        QTest::addColumn<bool>("valid");
        QTest::newRow("anchor") << QStringLiteral("chapter.xhtml#anchor") << quint64(1) << true;
        QTest::newRow("empty") << QString() << quint64(1) << false;
        QTest::newRow("generation") << QStringLiteral("chapter.xhtml") << quint64(0) << false;
        QTest::newRow("long") << QString(65537, 'x') << quint64(1) << false;
        QTest::newRow("nul") << QString(QChar(0)) << quint64(1) << false;
    }

    void resolveLinkValidation()
    {
        QFETCH(QString, uri);
        QFETCH(quint64, generation);
        QFETCH(bool, valid);
        using namespace paperbox;
        ::paperbox::internal::protocol::ResolveLinkRequest target { uri.toStdString(), generation };
        QCOMPARE(::paperbox::internal::protocol::isValidResolveLinkRequest(target), valid);
        const auto bytes =
            ::paperbox::internal::ipc::zpp_codec::encode(::paperbox::internal::protocol::RequestMessage { 1, target });
        QVERIFY(bytes);
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded));
        QCOMPARE(std::get<::paperbox::internal::protocol::ResolveLinkRequest>(decoded.payload).uri, target.uri);
        QCOMPARE(std::get<::paperbox::internal::protocol::ResolveLinkRequest>(decoded.payload).generation, generation);
    }

    void pageLinksNotificationRoundTrip()
    {
        using namespace paperbox;
        ::paperbox::model::Link link;
        link.left = 0.1;
        link.right = 0.9;
        link.target.valid = true;
        const ::paperbox::internal::protocol::NotificationMessage notification {
            ::paperbox::internal::protocol::PageLinksNotification { 7, { { 3, { link } } }, false, { } }
        };
        std::string error;
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(notification, &error);
        QVERIFY(bytes);
        ::paperbox::internal::protocol::NotificationMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error));
        const auto& output = std::get<::paperbox::internal::protocol::PageLinksNotification>(decoded.payload);
        QCOMPARE(output.generation, std::uint64_t(7));
        QCOMPARE(output.pages.size(), size_t(1));
        QCOMPARE(output.pages.front().page, 3);
        QCOMPARE(output.pages.front().links.size(), size_t(1));
    }

    void oversizedResponseReportsControlMessageLimit()
    {
        using namespace paperbox;
        ::paperbox::model::EmbeddedFile file;
        file.data.resize(::paperbox::internal::protocol::limit::MaxControlMessageBytes, 0x7f);
        const ::paperbox::internal::protocol::ResponseMessage response {
            9, ::paperbox::internal::protocol::EmbeddedFilesResponse { { std::move(file) } }, std::nullopt
        };
        std::string error;
        ::paperbox::internal::ipc::zpp_codec::EncodeError errorCode =
            ::paperbox::internal::ipc::zpp_codec::EncodeError::None;
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(response, &error, &errorCode);
        QVERIFY(!bytes);
        QCOMPARE(errorCode, ::paperbox::internal::ipc::zpp_codec::EncodeError::ControlMessageLimit);
        QVERIFY(error.find("message exceeds control-message limit") != std::string::npos);
    }
#ifdef PAPERBOX_DEBUG_ENABLED
    void typedDebugFormattingIncludesPayload()
    {
        using namespace paperbox;
        const ::paperbox::internal::protocol::RequestMessage request {
            12,
            ::paperbox::internal::protocol::SignRequest { { 9 },
                                                          { 2,
                                                            { 0.1, 0.2, 0.8, 0.9 },
                                                            "cert",
                                                            "Subject",
                                                            -1,
                                                            { .elements = ::paperbox::model::SignatureElementDefault,
                                                              .reason = "reason",
                                                              .location = "location",
                                                              .signingEpochSeconds = 1'788'804'840,
                                                              .signingDisplayDate = "Sep 7, 2026 13:14 CDT",
                                                              .backgroundImage = { } } } }
        };
        const auto requestText = ::paperbox::internal::ipc::debug::request(request);
        QVERIFY(requestText.rfind("[sign] id=12", 0) == 0);
        QVERIFY(requestText.find("sign") != std::string::npos);
        QVERIFY(requestText.find("elements=\"0x7f\"") != std::string::npos);
        QVERIFY(requestText.find("displayDate=\"Sep 7, 2026 13:14 CDT\"") != std::string::npos);
        QVERIFY(requestText.find("password") == std::string::npos);
        const ::paperbox::internal::protocol::NotificationMessage notification {
            ::paperbox::internal::protocol::SignInput { 4, "nonce", { "cert", { 0, 1, 255 } } }
        };
        const auto notificationText = ::paperbox::internal::ipc::debug::notification(notification);
        QVERIFY(notificationText.rfind("[sign-input] job=4", 0) == 0);
        QVERIFY(notificationText.find("password") == std::string::npos);
        QVERIFY(notificationText.find("0x0001ff") == std::string::npos);

        ::paperbox::internal::protocol::TextBoxesResponse textBoxes;
        for (int i = 0; i < 100; ++i)
            textBoxes.boxes.push_back({ std::string(80, 'x'), 0, 0, 1, 1, false });
        const auto responseText = ::paperbox::internal::ipc::debug::response({ 13, textBoxes, std::nullopt });
        QVERIFY(responseText.rfind("[text-boxes] id=13 count=100", 0) == 0);
        QVERIFY(responseText.find("details=") == std::string::npos);
        QVERIFY(responseText.find("rect=") == std::string::npos);
        QVERIFY(responseText.find("...<truncated>") == std::string::npos);

        // Colorized debug format
        const auto colorRequestText = ::paperbox::internal::ipc::debug::request(request, true);
        QVERIFY(colorRequestText.find("\033[1;94msign\033[0m") != std::string::npos);

        const auto releaseText = ::paperbox::internal::ipc::debug::request(
            { 15, ::paperbox::internal::protocol::ReleaseFrameSlotRequest { 2, 3 } }, true);
        QVERIFY(releaseText.find("\033[32mrelease-frame-slot\033[0m") != std::string::npos);

        const auto colorResponseText =
            ::paperbox::internal::ipc::debug::response({ 13, textBoxes, std::nullopt }, true);
        QVERIFY(colorResponseText.find("\033[33mtext-boxes\033[0m") != std::string::npos);

        const auto errorResponseText = ::paperbox::internal::ipc::debug::response(
            { 14,
              std::monostate { },
              ::paperbox::internal::protocol::Error { ::paperbox::model::ErrorCode::InvalidRequest, "op", "msg" } },
            true);
        QVERIFY(errorResponseText.find("\033[1;31merror\033[0m") != std::string::npos);
    }
#endif
    void malformedFramesAreRejected()
    {
        using namespace paperbox;
        ::paperbox::internal::protocol::RequestMessage input { 1,
                                                               ::paperbox::internal::protocol::PingRequest { "test" } };
        std::string error;
        auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(input, &error);
        QVERIFY(bytes);
        bytes->at(0) = std::byte { 0 };
        ::paperbox::internal::protocol::RequestMessage output;
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*bytes, &output, &error));
        bytes = ::paperbox::internal::ipc::zpp_codec::encode(input, &error);
        bytes->push_back(std::byte { 1 });
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*bytes, &output, &error));
    }

    void protocolEnvelopeValidation()
    {
        using namespace paperbox;
        std::string error;

        const auto zeroRequest = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage { 0, ::paperbox::internal::protocol::PingRequest { } },
            &error);
        QVERIFY(zeroRequest);
        ::paperbox::internal::protocol::RequestMessage requestOutput {
            9, ::paperbox::internal::protocol::CloseRequest { }
        };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*zeroRequest, &requestOutput, &error));
        QCOMPARE(requestOutput.id, std::uint64_t(9));
        QVERIFY(std::holds_alternative<::paperbox::internal::protocol::CloseRequest>(requestOutput.payload));

        const ::paperbox::internal::protocol::ResponseMessage contradictory {
            10,
            ::paperbox::internal::protocol::PingResponse { "0.6.0", 1, { }, { } },
            ::paperbox::internal::protocol::Error { ::paperbox::model::ErrorCode::Internal, "test", "error" },
        };
        const auto contradictoryBytes = ::paperbox::internal::ipc::zpp_codec::encode(contradictory, &error);
        QVERIFY(contradictoryBytes);
        ::paperbox::internal::protocol::ResponseMessage responseOutput { 11, std::monostate { }, std::nullopt };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*contradictoryBytes, &responseOutput, &error));
        QCOMPARE(responseOutput.id, std::uint64_t(11));
        QVERIFY(std::holds_alternative<std::monostate>(responseOutput.payload));

        const ::paperbox::internal::protocol::NotificationMessage negativePage {
            ::paperbox::internal::protocol::PageLinksNotification { 1, { { -1, { } } }, false, { } }
        };
        const auto negativePageBytes = ::paperbox::internal::ipc::zpp_codec::encode(negativePage, &error);
        QVERIFY(negativePageBytes);
        ::paperbox::internal::protocol::NotificationMessage notificationOutput {
            ::paperbox::internal::protocol::SignInput { 1, "nonce", { "cert", { } } }
        };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*negativePageBytes, &notificationOutput, &error));
        QVERIFY(std::holds_alternative<::paperbox::internal::protocol::SignInput>(notificationOutput.payload));

        const ::paperbox::internal::protocol::NotificationMessage outOfRangePage {
            ::paperbox::internal::protocol::PageLinksNotification { 1, { { 999999, { } } }, false, { } }
        };
        const auto outOfRangePageBytes = ::paperbox::internal::ipc::zpp_codec::encode(outOfRangePage, &error);
        QVERIFY(outOfRangePageBytes);
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*outOfRangePageBytes, &notificationOutput, &error));
    }

    void annotationCodecPreservesFiniteGeometry()
    {
        ::paperbox::model::Annotation annotation;
        annotation.x0 = -5.0;
        annotation.y0 = 2.0;
        annotation.x1 = 5.0;
        annotation.y1 = -2.0;
        annotation.extras.points.push_back({ -1.0, 2.0 });
        annotation.extras.caretSymbolP = true;
        std::string error;
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage {
                47, ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation } },
            &error);
        QVERIFY2(encoded, error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
        const auto& decodedAnnotation =
            std::get<::paperbox::internal::protocol::AnnotationAddRequest>(decoded.payload).annotation;
        QCOMPARE(decodedAnnotation.x0, annotation.x0);
        QCOMPARE(decodedAnnotation.y0, annotation.y0);
        QCOMPARE(decodedAnnotation.x1, annotation.x1);
        QCOMPARE(decodedAnnotation.y1, annotation.y1);
        QCOMPARE(decodedAnnotation.extras.points.front().x, annotation.extras.points.front().x);
        QVERIFY(decodedAnnotation.extras.caretSymbolP);
    }

    void annotationCodecPreservesProtocolValues()
    {
        ::paperbox::model::Annotation annotation;
        annotation.subtype = ::paperbox::model::AnnotationType::Projection;
        annotation.flags = ::paperbox::model::annotationFlagValue(::paperbox::model::AnnotationFlag::Invisible)
            | ::paperbox::model::annotationFlagValue(::paperbox::model::AnnotationFlag::LockedContents);
        annotation.extras.style.intent = ::paperbox::model::AnnotationIntent::StampSnapshot;
        annotation.extras.style.firstLineEnding = ::paperbox::model::AnnotationLineEnding::Slash;
        annotation.extras.style.lastLineEnding = ::paperbox::model::AnnotationLineEnding::RClosedArrow;

        std::string error;
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage {
                48, ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation } },
            &error);
        QVERIFY2(encoded, error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
        const auto& decodedAnnotation =
            std::get<::paperbox::internal::protocol::AnnotationAddRequest>(decoded.payload).annotation;
        QCOMPARE(decodedAnnotation.subtype, ::paperbox::model::AnnotationType::Projection);
        QCOMPARE(decodedAnnotation.flags, annotation.flags);
        QCOMPARE(*decodedAnnotation.extras.style.intent, ::paperbox::model::AnnotationIntent::StampSnapshot);
        QCOMPARE(*decodedAnnotation.extras.style.firstLineEnding, ::paperbox::model::AnnotationLineEnding::Slash);
        QCOMPARE(*decodedAnnotation.extras.style.lastLineEnding, ::paperbox::model::AnnotationLineEnding::RClosedArrow);
    }

    void commandServiceDispatchesTypedPing()
    {
        ::paperbox::worker::runtime::CommandService service({ });
        const auto response = service.dispatch({ 9, ::paperbox::internal::protocol::PingRequest { "test" } });
        QVERIFY(!response.error);
        QVERIFY(std::get_if<::paperbox::internal::protocol::PingResponse>(&response.payload));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingResponse>(response.payload).compat,
                 std::string(::paperbox::internal::ipc::COMPAT));
        QCOMPARE(std::get<::paperbox::internal::protocol::PingResponse>(response.payload).engineVersion,
                 std::string(FZ_VERSION));

        const auto invalidRelease =
            service.dispatch({ 10, ::paperbox::internal::protocol::ReleaseFrameSlotRequest { } });
        QVERIFY(invalidRelease.error);
        QCOMPARE(invalidRelease.error->code, ::paperbox::model::ErrorCode::InvalidRequest);

        const auto staleRelease =
            service.dispatch({ 11, ::paperbox::internal::protocol::ReleaseFrameSlotRequest { 1, 1 } });
        QVERIFY(!staleRelease.error);
    }

    void commandServiceValidatesRequestsBeforeHandlers()
    {
        using namespace ::paperbox;
        worker::runtime::CommandService service({ });

        const auto invalidRender =
            service.dispatch({ 12, ::paperbox::internal::protocol::RenderRequest { 0, 0, 100, std::nullopt } });
        QVERIFY(invalidRender.error);
        QCOMPARE(invalidRender.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidRender.error->operation, std::string("render"));

        // Geometry over the hard cap is request-level invalid before a document
        // is consulted; the render frame budget still enforces resource limits.
        const auto oversizedRender =
            service.dispatch({ 17,
                               ::paperbox::internal::protocol::RenderRequest {
                                   0, ::paperbox::limit::MaxRenderDimension + 1, 100, std::nullopt } });
        QVERIFY(oversizedRender.error);
        QCOMPARE(oversizedRender.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(oversizedRender.error->operation, std::string("render"));

        ::paperbox::model::DocumentSettings invalidSettings;
        invalidSettings.epub.fontSize = 99;
        const auto invalidSettingsResponse =
            service.dispatch({ 13, ::paperbox::internal::protocol::SettingsRequest { invalidSettings } });
        QVERIFY(invalidSettingsResponse.error);
        QCOMPARE(invalidSettingsResponse.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidSettingsResponse.error->operation, std::string("settings"));

        const auto invalidForm = service.dispatch(
            { 14, ::paperbox::model::FormUpdateRequest { { }, ::paperbox::model::FormTextValue { } } });
        QVERIFY(invalidForm.error);
        QCOMPARE(invalidForm.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidForm.error->operation, std::string("form_update"));

        const auto invalidButton = service.dispatch({ 18, ::paperbox::model::FormButtonClickRequest { } });
        QVERIFY(invalidButton.error);
        QCOMPARE(invalidButton.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidButton.error->operation, std::string("form_button_click"));

        const auto invalidSign = service.dispatch({ 15, ::paperbox::internal::protocol::SignRequest { } });
        QVERIFY(invalidSign.error);
        QCOMPARE(invalidSign.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidSign.error->operation, std::string("sign"));

        const auto validSettingsResponse =
            service.dispatch({ 16, ::paperbox::internal::protocol::SettingsRequest { } });
        QVERIFY(!validSettingsResponse.error);
    }

    void commandServiceDisconnectedRequestsFailClosed()
    {
        using namespace ::paperbox;
        using namespace ::paperbox::internal::protocol;

        worker::runtime::CommandService service({ });
        ::paperbox::internal::protocol::OpenRequest open;
        open.file.transferId = 1;
        open.displayName = "document.pdf";
        ::paperbox::internal::protocol::ExportRequest exportRequest;
        exportRequest.output.transferId = 1;
        exportRequest.options.formatId = "pdf";
        exportRequest.options.profileId = model::ExportProfileId::Native;
        ::paperbox::internal::protocol::SignRequest signRequest;
        signRequest.file.transferId = 1;
        signRequest.options.page = 0;
        signRequest.options.rectangle = { 0.1, 0.1, 0.5, 0.5 };
        ::paperbox::internal::protocol::OcrPageRequest ocrRequest;
        ocrRequest.file.transferId = 1;
        ocrRequest.page = 0;
        ocrRequest.language = "eng";

        struct DispatchCase {
            RequestPayload payload;
            std::optional<model::ErrorCode> error;
            std::string_view operation;
        };

        const std::vector<DispatchCase> cases {
            { open, model::ErrorCode::InvalidRequest, "open" },
            { RenderRequest { 0, 100, 100, std::nullopt }, model::ErrorCode::NotOpen, "render" },
            { TextBoxesRequest { 0, 72, 72, false }, model::ErrorCode::NotOpen, "text_boxes" },
            { ocrRequest, model::ErrorCode::InvalidRequest, "ocr_page" },
            { OcrResultRequest { 1 }, model::ErrorCode::NotOpen, "ocr_result" },
            { CancelOcrJobsRequest { }, std::nullopt, { } },
            { MetadataRequest { }, model::ErrorCode::NotOpen, "metadata" },
            { SynopsisRequest { }, model::ErrorCode::NotOpen, "synopsis" },
            { FontsRequest { 0 }, model::ErrorCode::NotOpen, "fonts" },
            { EmbeddedFilesRequest { }, model::ErrorCode::NotOpen, "embedded_files" },
            { AnnotationAddRequest { 0, model::Annotation { } }, model::ErrorCode::NotOpen, "annot_add" },
            { AnnotationModifyRequest { { 0, { "handle" }, model::Annotation { }, true } },
              model::ErrorCode::NotOpen,
              "annot_modify" },
            { AnnotationRemoveRequest { 0, { "handle" } }, model::ErrorCode::NotOpen, "annot_remove" },
            { OutputFormatsRequest { }, model::ErrorCode::NotOpen, "output_formats" },
            { exportRequest, model::ErrorCode::InvalidRequest, "export" },
            { signRequest, model::ErrorCode::InvalidRequest, "sign" },
            { SignReply { }, model::ErrorCode::InvalidRequest, "request" },
            { model::FormUpdateRequest { "handle", model::FormTextValue { "value" } },
              model::ErrorCode::NotOpen,
              "form_update" },
            { model::FormResetRequest { "handle" }, model::ErrorCode::NotOpen, "form_reset" },
            { model::FormButtonClickRequest { "handle" }, model::ErrorCode::NotOpen, "form_button_click" },
            { LayersRequest { }, model::ErrorCode::NotOpen, "layers" },
            { model::SetLayerRequest { 1, 1, true }, model::ErrorCode::NotOpen, "set-layer" },
            { ResolveLinkRequest { "destination", 1 }, model::ErrorCode::NotOpen, "resolve-link" },
        };
        std::uint64_t id = 100;
        for (const auto& row : cases) {
            const auto response = service.dispatch({ id++, row.payload });
            QCOMPARE(response.id, id - 1);
            if (row.error) {
                QVERIFY(response.error);
                QCOMPARE(response.error->code, *row.error);
                QCOMPARE(response.error->operation, std::string(row.operation));
                QVERIFY(std::holds_alternative<std::monostate>(response.payload));
            } else {
                QVERIFY(!response.error);
            }
        }

        // Request-level validation runs before document lookup for every
        // validated variant, keeping malformed calls from reaching handlers.
        const std::vector<DispatchCase> invalid {
            { OpenRequest { }, model::ErrorCode::InvalidRequest, "open" },
            { ResolveLinkRequest { }, model::ErrorCode::InvalidRequest, "resolve-link" },
            { TextBoxesRequest { -1, 72, 72, false }, model::ErrorCode::InvalidRequest, "text_boxes" },
            { OcrPageRequest { }, model::ErrorCode::InvalidRequest, "ocr_page" },
            { AnnotationAddRequest { -1, model::Annotation { } }, model::ErrorCode::InvalidRequest, "annot_add" },
            { AnnotationModifyRequest { { -1, { }, model::Annotation { }, true } },
              model::ErrorCode::InvalidRequest,
              "annot_modify" },
            { AnnotationRemoveRequest { -1, { } }, model::ErrorCode::InvalidRequest, "annot_remove" },
            { ExportRequest { }, model::ErrorCode::InvalidRequest, "export" },
            { model::FormResetRequest { }, model::ErrorCode::InvalidRequest, "form_reset" },
        };
        for (const auto& row : invalid) {
            const auto response = service.dispatch({ id++, row.payload });
            QVERIFY(response.error);
            QCOMPARE(response.error->code, model::ErrorCode::InvalidRequest);
            QCOMPARE(response.error->operation, std::string(row.operation));
        }

        const int invalidTypeFd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        QVERIFY(invalidTypeFd >= 0);
        std::string openError;
        QVERIFY(!service.openFd(invalidTypeFd, "bad.bin", static_cast<model::DocumentType>(255), &openError));
        QCOMPARE(openError, std::string("document type is unknown"));
        const int acceleratorFd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        QVERIFY(acceleratorFd >= 0);
        openError.clear();
        const std::vector<std::uint8_t> oversizedAccelerator(
            ::paperbox::internal::protocol::limit::MaxEpubAcceleratorBytes + 1);
        QVERIFY(
            !service.openFd(acceleratorFd, "book.epub", model::DocumentType::Epub, &openError, oversizedAccelerator));
        QCOMPARE(openError, std::string("EPUB accelerator exceeds limit"));
        const auto unknownOpen = service.openFdResponse(1, -1, "bad.bin", { }, model::DocumentType::Unknown);
        QVERIFY(unknownOpen.error);
        QCOMPARE(unknownOpen.error->operation, std::string("open"));
        QVERIFY(unknownOpen.error->message.find("unknown") != std::string::npos);

        QVERIFY(service.ocrCompletionFd() >= 0);
        QVERIFY(service.drainOcrNotifications().empty());
        QVERIFY(!service.takeOcrResult(1));
        QVERIFY(!service.processPageLinks());
        QVERIFY(service.document() == nullptr);

        model::DocumentSettings idleTrimOff;
        idleTrimOff.idleTrimAggressiveness = model::IdleTrimLevel::Off;
        QVERIFY(!service.dispatch({ 900, SettingsRequest { idleTrimOff } }).error);
        QVERIFY(!service.maybeIdleTrim(std::chrono::hours(1)));
        model::DocumentSettings aggressive;
        aggressive.idleTrimAggressiveness = model::IdleTrimLevel::Aggressive;
        QVERIFY(!service.dispatch({ 901, SettingsRequest { aggressive } }).error);
        QCOMPARE(service.idleTrimPollMs(), 1000);
        QVERIFY(!service.maybeIdleTrim(std::chrono::milliseconds(0)));
    }

    void commandServiceDocumentOperations()
    {
        using namespace ::paperbox;
        using namespace ::paperbox::internal::protocol;

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString pdfPath = directory.filePath(QStringLiteral("commands.pdf"));
        fz_context* context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        createTextPDF(context, pdfPath);
        fz_drop_context(context);

        QFile pdf(pdfPath);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        worker::runtime::CommandService service({ });
        const auto opened = service.openFdResponse(1, ::dup(pdf.handle()), "commands.pdf");
        QVERIFY2(!opened.error, opened.error ? opened.error->message.c_str() : "");
        const auto generation = std::get<OpenResponse>(opened.payload).linkGeneration;
        QVERIFY(service.hasPendingPageLinks());
        const auto links = service.processPageLinks();
        QVERIFY(links);
        QCOMPARE(links->generation, generation);
        QCOMPARE(links->pages.size(), std::size_t(1));
        QVERIFY(!service.hasPendingPageLinks());

        const auto synopsis = service.dispatch({ 2, SynopsisRequest { true } });
        QVERIFY2(!synopsis.error, synopsis.error ? synopsis.error->message.c_str() : "");
        QVERIFY(std::holds_alternative<OutlineResponse>(synopsis.payload));

        const auto allFonts = service.dispatch({ 3, FontsRequest { -1 } });
        QVERIFY2(!allFonts.error, allFonts.error ? allFonts.error->message.c_str() : "");
        QVERIFY(!std::get<FontsResponse>(allFonts.payload).fonts.empty());
        const auto invalidFonts = service.dispatch({ 4, FontsRequest { 1 } });
        QVERIFY(invalidFonts.error);
        QCOMPARE(invalidFonts.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidFonts.error->operation, std::string("fonts"));

        const auto layers = service.dispatch({ 5, LayersRequest { } });
        QVERIFY2(!layers.error, layers.error ? layers.error->message.c_str() : "");
        QCOMPARE(std::get<model::LayersResponse>(layers.payload).generation, generation);
        const auto staleLayer = service.dispatch({ 6, model::SetLayerRequest { generation + 1, 0, true } });
        QVERIFY(staleLayer.error);
        QCOMPARE(staleLayer.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(staleLayer.error->message, std::string("stale layer generation"));
        const auto invalidLayer = service.dispatch({ 7, model::SetLayerRequest { generation, 123456, true } });
        QVERIFY(invalidLayer.error);
        QCOMPARE(invalidLayer.error->code, model::ErrorCode::InvalidRequest);
        QVERIFY(invalidLayer.error->message.find("out of range") != std::string::npos);

        const auto staleLink = service.dispatch({ 8, ResolveLinkRequest { "https://example.com", generation + 1 } });
        QVERIFY(staleLink.error);
        QCOMPARE(staleLink.error->code, model::ErrorCode::InvalidRequest);
        const auto externalLink =
            service.dispatch({ 9, ResolveLinkRequest { "https://example.com", generation } });
        QVERIFY2(!externalLink.error, externalLink.error ? externalLink.error->message.c_str() : "");
        const auto& target = std::get<ResolveLinkResponse>(externalLink.payload).target;
        QVERIFY(!target.external && !target.valid && target.uri.empty());

        const auto invalidTextBoxes = service.dispatch({ 10, TextBoxesRequest { 1, 72, 72, false } });
        QVERIFY(invalidTextBoxes.error);
        QCOMPARE(invalidTextBoxes.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidTextBoxes.error->operation, std::string("text_boxes"));

        const auto invalidAnnotationAdd =
            service.dispatch({ 11, AnnotationAddRequest { 1, model::Annotation { } } });
        QVERIFY(invalidAnnotationAdd.error);
        QCOMPARE(invalidAnnotationAdd.error->code, model::ErrorCode::InvalidRequest);
        const auto invalidAnnotationModify = service.dispatch(
            { 12,
              AnnotationModifyRequest {
                  { 0, model::AnnotationHandle { "missing" }, model::Annotation { }, true } } });
        QVERIFY(invalidAnnotationModify.error);
        QCOMPARE(invalidAnnotationModify.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidAnnotationModify.error->operation, std::string("annot_modify"));
        const auto invalidAnnotationRemove =
            service.dispatch({ 13, AnnotationRemoveRequest { 0, model::AnnotationHandle { "missing" } } });
        QVERIFY(invalidAnnotationRemove.error);
        QCOMPARE(invalidAnnotationRemove.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidAnnotationRemove.error->operation, std::string("annot_remove"));

        const auto invalidFormUpdate =
            service.dispatch({ 14, model::FormUpdateRequest { "missing", model::FormTextValue { "value" } } });
        QVERIFY(invalidFormUpdate.error);
        QCOMPARE(invalidFormUpdate.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidFormUpdate.error->operation, std::string("form_update"));
        const auto invalidFormReset = service.dispatch({ 15, model::FormResetRequest { "missing" } });
        QVERIFY(invalidFormReset.error);
        QCOMPARE(invalidFormReset.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidFormReset.error->operation, std::string("form_reset"));
        const auto invalidFormClick = service.dispatch({ 16, model::FormButtonClickRequest { "missing" } });
        QVERIFY(invalidFormClick.error);
        QCOMPARE(invalidFormClick.error->code, model::ErrorCode::InvalidRequest);
        QCOMPARE(invalidFormClick.error->operation, std::string("form_button_click"));

        const auto settings = service.dispatch({ 17, SettingsRequest { model::DocumentSettings { } } });
        QVERIFY(!settings.error);
        const auto textAttachments = service.dispatch({ 18, EmbeddedFilesRequest { } });
        QVERIFY2(!textAttachments.error, textAttachments.error ? textAttachments.error->message.c_str() : "");
        QVERIFY(std::get<EmbeddedFilesResponse>(textAttachments.payload).files.empty());

        const QString attachmentPath = directory.filePath(QStringLiteral("attachments.pdf"));
        context = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
        QVERIFY(context);
        QVERIFY(createAttachmentPDF(
            context, attachmentPath, static_cast<std::int64_t>(worker::runtime::MaxEmbeddedFileBytes) + 1));
        fz_drop_context(context);
        QFile attachments(attachmentPath);
        QVERIFY(attachments.open(QIODevice::ReadOnly));
        const auto attachmentOpen = service.openFdResponse(19, ::dup(attachments.handle()), "attachments.pdf");
        QVERIFY2(!attachmentOpen.error, attachmentOpen.error ? attachmentOpen.error->message.c_str() : "");
        const auto limitedAttachments = service.dispatch({ 20, EmbeddedFilesRequest { } });
        QVERIFY(limitedAttachments.error);
        QCOMPARE(limitedAttachments.error->code, model::ErrorCode::ResourceLimit);
        QCOMPARE(limitedAttachments.error->operation, std::string("embedded_files"));
    }

    void validatesAnnotationExtensionContent_data()
    {
        using Value = ::paperbox::model::Value;
        QTest::addColumn<Value::Object>("extension");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("empty") << Value::Object { } << true;
        QTest::newRow("all-scalar-types") << Value::Object { { "null", Value { } },
                                                             { "bool", Value { true } },
                                                             { "integer", Value { std::int64_t(42) } },
                                                             { "number", Value { 1.5 } },
                                                             { "string", Value { std::string("metadata") } },
                                                             { "bytes", Value { Value::Bytes { 0, 255 } } } }
                                          << true;
        QTest::newRow("nested-containers")
            << Value::Object { { "array",
                                 Value { Value::Array { Value { Value::Object { { "leaf", Value { 2.0 } } } },
                                                        Value { Value::Array { } } } } } }
            << true;
        QTest::newRow("empty-root-key") << Value::Object { { "", Value { } } } << false;
        QTest::newRow("empty-nested-key")
            << Value::Object { { "object", Value { Value::Object { { "", Value { true } } } } } } << false;
        QTest::newRow("nan") << Value::Object { { "number", Value { std::numeric_limits<double>::quiet_NaN() } } }
                             << false;
        QTest::newRow("positive-infinity")
            << Value::Object { { "number", Value { std::numeric_limits<double>::infinity() } } } << false;
        QTest::newRow("negative-infinity")
            << Value::Object { { "number", Value { -std::numeric_limits<double>::infinity() } } } << false;
        QTest::newRow("invalid-array-element") << Value::Object {
            { "array", Value { Value::Array { Value { true }, Value { std::numeric_limits<double>::infinity() } } } }
        } << false;
        QTest::newRow("invalid-object-value") << Value::Object {
            { "object", Value { Value::Object { { "number", Value { std::numeric_limits<double>::quiet_NaN() } } } } }
        } << false;
    }

    void validatesAnnotationExtensionContent()
    {
        using Value = ::paperbox::model::Value;
        QFETCH(Value::Object, extension);
        QFETCH(bool, accepted);
        ::paperbox::model::Annotation annotation;
        annotation.extras.extension = extension;
        std::string_view reason = "unchanged";
        QCOMPARE(::paperbox::model::isValidAnnotation(annotation, &reason), accepted);
        QCOMPARE(reason, std::string_view(accepted ? "unchanged" : "annotation extension is invalid"));
        QCOMPARE(::paperbox::model::isValidAnnotation(annotation, nullptr), accepted);
        if (!accepted) {
            ::paperbox::worker::runtime::CommandService service({ });
            const auto response =
                service.dispatch({ 1, ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation } });
            QVERIFY(response.error);
            QCOMPARE(response.error->code, ::paperbox::model::ErrorCode::InvalidRequest);
            QCOMPARE(response.error->message, std::string("annotation extension is invalid"));
        }
    }

    void annotationExtensionsRoundTripThroughCodec()
    {
        using namespace ::paperbox;
        ::paperbox::model::Annotation annotation;
        annotation.extras.extension = {
            { "null", ::paperbox::model::Value { } },
            { "bool", ::paperbox::model::Value { true } },
            { "integer", ::paperbox::model::Value { std::int64_t(-42) } },
            { "number", ::paperbox::model::Value { 1.5 } },
            { "string", ::paperbox::model::Value { std::string("metadata") } },
            { "bytes", ::paperbox::model::Value { ::paperbox::model::Value::Bytes { 0, 255 } } },
            { "array",
              ::paperbox::model::Value { ::paperbox::model::Value::Array { ::paperbox::model::Value {
                  ::paperbox::model::Value::Object { { "leaf", ::paperbox::model::Value { true } } } } } } }
        };
        const ::paperbox::internal::protocol::RequestMessage request {
            42, ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation }
        };
        std::string error;
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(request, &error);
        QVERIFY2(encoded, error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
        QCOMPARE(decoded.id, request.id);
        const auto* addition = std::get_if<::paperbox::internal::protocol::AnnotationAddRequest>(&decoded.payload);
        QVERIFY(addition);
        const auto& values = addition->annotation.extras.extension;
        QCOMPARE(values.size(), annotation.extras.extension.size());
        for (const auto& [key, expected] : annotation.extras.extension) {
            const auto value = values.find(key);
            QVERIFY2(value != values.end(), key.c_str());
            QCOMPARE(value->second.data.index(), expected.data.index());
        }
        QVERIFY(std::holds_alternative<std::monostate>(values.at("null").data));
        QCOMPARE(std::get<bool>(values.at("bool").data), true);
        QCOMPARE(std::get<std::int64_t>(values.at("integer").data), std::int64_t(-42));
        QCOMPARE(std::get<double>(values.at("number").data), 1.5);
        QCOMPARE(std::get<std::string>(values.at("string").data), std::string("metadata"));
        QCOMPARE(std::get<::paperbox::model::Value::Bytes>(values.at("bytes").data),
                 ::paperbox::model::Value::Bytes({ 0, 255 }));
        const auto& array = std::get<::paperbox::model::Value::Array>(values.at("array").data);
        QCOMPARE(array.size(), std::size_t(1));
        const auto* object = std::get_if<::paperbox::model::Value::Object>(&array.front().data);
        QVERIFY(object);
        const auto leaf = object->find("leaf");
        QVERIFY(leaf != object->end());
        const auto* leafValue = std::get_if<bool>(&leaf->second.data);
        QVERIFY(leafValue);
        QVERIFY(*leafValue);
        QVERIFY(::paperbox::model::isValidAnnotation(addition->annotation));
    }

    void boundsAnnotationExtensionDepth_data()
    {
        QTest::addColumn<int>("depth");
        QTest::addColumn<bool>("objects");
        QTest::addColumn<bool>("accepted");
        const int limit = static_cast<int>(::paperbox::limit::MaxAnnotationExtensionDepth);
        QTest::newRow("array-at-limit") << limit << false << true;
        QTest::newRow("array-over-limit") << limit + 1 << false << false;
        QTest::newRow("object-at-limit") << limit << true << true;
        QTest::newRow("object-over-limit") << limit + 1 << true << false;
    }

    void boundsAnnotationExtensionDepth()
    {
        QFETCH(int, depth);
        QFETCH(bool, objects);
        QFETCH(bool, accepted);
        using Value = ::paperbox::model::Value;
        Value leaf { true };
        // The root object's member is at depth 1; each container adds a level.
        for (int level = 1; level < depth; ++level) {
            if (objects)
                leaf = Value { Value::Object { { "nested", std::move(leaf) } } };
            else
                leaf = Value { Value::Array { std::move(leaf) } };
        }
        ::paperbox::model::Annotation annotation;
        annotation.extras.extension.emplace("root", std::move(leaf));
        std::string_view reason;
        QCOMPARE(::paperbox::model::isValidAnnotation(annotation, &reason), accepted);
        if (!accepted)
            QCOMPARE(reason, std::string_view("annotation extension is invalid"));
    }

    void boundsAnnotationExtensionEntries_data()
    {
        QTest::addColumn<int>("shape");
        QTest::addColumn<bool>("overLimit");
        for (const auto& [name, shape] : { std::pair { "flat", 0 }, { "array", 1 }, { "sibling-arrays", 2 } }) {
            QTest::newRow(qPrintable(QString::fromLatin1(name) + "-at-limit")) << shape << false;
            QTest::newRow(qPrintable(QString::fromLatin1(name) + "-over-limit")) << shape << true;
        }
    }

    void boundsAnnotationExtensionEntries()
    {
        QFETCH(int, shape);
        QFETCH(bool, overLimit);
        using Value = ::paperbox::model::Value;
        ::paperbox::model::Annotation annotation;
        // Include the root and each array in the aggregate entry budget.
        const std::size_t total = ::paperbox::limit::MaxAnnotationExtensionEntries + (overLimit ? 1u : 0u);
        if (shape == 0) {
            for (std::size_t index = 1; index < total; ++index)
                annotation.extras.extension.emplace(std::to_string(index), Value { true });
        } else if (shape == 1) {
            annotation.extras.extension.emplace("array", Value { Value::Array(total - 2) });
        } else {
            const std::size_t leaves = total - 3;
            annotation.extras.extension.emplace("first", Value { Value::Array(leaves / 2) });
            annotation.extras.extension.emplace("second", Value { Value::Array(leaves - leaves / 2) });
        }
        std::string_view reason;
        QCOMPARE(::paperbox::model::isValidAnnotation(annotation, &reason), !overLimit);
        if (overLimit)
            QCOMPARE(reason, std::string_view("annotation extension is invalid"));
    }

    void validationHelpers()
    {
        using namespace paperbox::model;
        using namespace ::paperbox::internal::protocol;

        // Request-level validation is shared by the plugin and worker. The
        // worker-side command test above verifies that these rules run before
        // document state or descriptor ownership is consulted.
        std::string_view reason;
        QVERIFY(isValidFileTransfer({ 1 }, &reason));
        QVERIFY(!isValidFileTransfer({ 0 }, &reason));

        QVERIFY(isValidRenderRequest({ 0, 640, 480, RenderTile { 10, 10, 100, 100 } }, &reason));
        QVERIFY(!isValidRenderRequest({ 0, 0, 480, std::nullopt }, &reason));
        QVERIFY(!isValidRenderRequest({ 0, 640, 480, RenderTile { 600, 10, 100, 100 } }, &reason));

        QVERIFY(isValidTextBoxesRequest({ 0, 72, 144, false }, &reason));
        QVERIFY(!isValidTextBoxesRequest({ 0, 0, 144, false }, &reason));
        QVERIFY(isValidOcrPageRequest({ { 1 }, 0, 225, "eng" }, &reason));
        QVERIFY(!isValidOcrPageRequest({ { 0 }, 0, 225, "eng" }, &reason));

        DocumentSettings invalidTheme;
        invalidTheme.documentTheme = static_cast<DocumentTheme>(4);
        QVERIFY(!isValidDocumentSettings(invalidTheme, &reason));
        DocumentSettings validSettings;
        QVERIFY(isValidDocumentSettings(validSettings, &reason));
        validSettings.documentTheme = DocumentTheme::Twilight;
        QVERIFY(isValidDocumentSettings(validSettings, &reason));
        validSettings.documentTheme = DocumentTheme::Dusk;
        QVERIFY(isValidDocumentSettings(validSettings, &reason));
        validSettings.memoryCacheBytes = ::paperbox::limit::MaxDocumentMemoryCacheBytes + 1;
        QVERIFY(!isValidDocumentSettings(validSettings, &reason));

        // Render Tile validation
        QVERIFY(isValidRenderTile(1000, 1000, 0, 0, 1000, 1000));
        QVERIFY(isValidRenderTile(1000, 1000, 100, 100, 200, 200));
        QVERIFY(!isValidRenderTile(1000, 1000, -1, 0, 100, 100));
        QVERIFY(!isValidRenderTile(1000, 1000, 0, -1, 100, 100));
        QVERIFY(!isValidRenderTile(1000, 1000, 0, 0, 0, 100));
        QVERIFY(!isValidRenderTile(1000, 1000, 0, 0, 100, 0));
        QVERIFY(!isValidRenderTile(1000, 1000, 900, 900, 200, 200));
        QVERIFY(!isValidRenderTile(1000, 1000, 1001, 0, 10, 10));

        // DPI validation
        QVERIFY(isValidDpi(72.0, 72.0));
        QVERIFY(isValidDpi(300.0, 300.0));
        QVERIFY(!isValidDpi(0.0, 72.0));
        QVERIFY(!isValidDpi(72.0, -1.0));

        // OCR DPI validation
        QVERIFY(isValidOcrDpi(72.0f));
        QVERIFY(isValidOcrDpi(300.0f));
        QVERIFY(isValidOcrDpi(600.0f));
        QVERIFY(!isValidOcrDpi(71.9f));
        QVERIFY(!isValidOcrDpi(600.1f));

        // EPUB custom CSS base64 validation
        QVERIFY(isValidEpubCustomCssBase64(""));
        QVERIFY(isValidEpubCustomCssBase64("AA=="));
        QVERIFY(isValidEpubCustomCssBase64("QUJD"));
        QVERIFY(isValidEpubCustomCssBase64("QUJDRA=="));
        // Padding is optional, but '=' must sit in the last two positions only.
        QVERIFY(!isValidEpubCustomCssBase64("A="));
        QVERIFY(!isValidEpubCustomCssBase64("AB=C"));
        QVERIFY(!isValidEpubCustomCssBase64("AAAA===="));
        QVERIFY(!isValidEpubCustomCssBase64("AAA=AAAA"));
        // URL-safe alphabet and whitespace are rejected.
        QVERIFY(!isValidEpubCustomCssBase64("A-B_"));
        QVERIFY(!isValidEpubCustomCssBase64("AAA "));
        QVERIFY(!isValidEpubCustomCssBase64("\nAAA"));
        // Alignment and the stored byte cap.
        QVERIFY(!isValidEpubCustomCssBase64("AAAAA"));
        QVERIFY(!isValidEpubCustomCssBase64(std::string(::paperbox::limit::MaxEpubCustomCssBase64Bytes + 1, 'A')));
        QVERIFY(isValidEpubCustomCssBase64(std::string(::paperbox::limit::MaxEpubCustomCssBase64Bytes, 'A')));

        // Generic base64 syntax carries no size cap.
        QVERIFY(isValidBase64(""));
        QVERIFY(isValidBase64("QUJDRA=="));
        QVERIFY(isValidBase64(std::string(::paperbox::limit::MaxEpubCustomCssBase64Bytes + 8, 'A')));
        QVERIFY(!isValidBase64("A="));
        QVERIFY(!isValidEpubCustomCssBase64(std::string(::paperbox::limit::MaxEpubCustomCssBase64Bytes + 8, 'A')));

        // Annotation validation
        Annotation validAnnot;
        validAnnot.x0 = 0.1;
        validAnnot.y0 = 0.1;
        validAnnot.x1 = 0.9;
        validAnnot.y1 = 0.9;
        validAnnot.contents = "Test annotation";
        validAnnot.author = "Author";
        validAnnot.uuid = "uuid-1234";
        QVERIFY(isValidAnnotation(validAnnot, &reason));

        Annotation invalidCoord = validAnnot;
        invalidCoord.x0 = -0.1;
        QVERIFY(isValidAnnotation(invalidCoord, &reason));

        Annotation invertedCoord = validAnnot;
        invertedCoord.x0 = 0.9;
        invertedCoord.x1 = 0.1;
        QVERIFY(isValidAnnotation(invertedCoord, &reason));

        Annotation invalidUtf8 = validAnnot;
        invalidUtf8.contents = "\xff\xfe";
        QVERIFY(!isValidAnnotation(invalidUtf8, &reason));

        Annotation embeddedNul = validAnnot;
        embeddedNul.author = std::string("author\0suffix", 13);
        QVERIFY(!isValidAnnotation(embeddedNul, &reason));

        QVERIFY(isValidAnnotationAddRequest({ 0, validAnnot }, &reason));
        QVERIFY(isValidAnnotationModifyRequest({ { 0, { "annotation" }, validAnnot, true } }, &reason));
        QVERIFY(isValidAnnotationRemoveRequest({ 0, { "annotation" } }, &reason));
        QVERIFY(!isValidAnnotationRemoveRequest({ 0, { } }, &reason));

        SignRequest sign;
        sign.file.transferId = 1;
        sign.options.page = 0;
        sign.options.rectangle = { 0.1, 0.1, 0.9, 0.9 };
        sign.options.certificateNickname = "certificate";
        QVERIFY(isValidSignRequest(sign, &reason));
        sign.options.appearance.elements = 0x80;
        QVERIFY(!isValidSignRequest(sign, &reason));
    }

    void validatesStampImage_data()
    {
        QTest::addColumn<QByteArray>("png");
        QTest::addColumn<bool>("supplied");
        QTest::addColumn<bool>("stamp");
        QTest::addColumn<bool>("valid");
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(QColor(255, 0, 0, 128));
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
        QTest::newRow("preserve") << QByteArray { } << false << true << true;
        QTest::newRow("native") << QByteArray { } << true << true << true;
        QTest::newRow("bitmap") << png << true << true << true;
        QTest::newRow("non-stamp-bitmap") << png << true << false << false;
        QTest::newRow("non-stamp-clear") << QByteArray { } << true << false << false;
        QTest::newRow("not-png") << QByteArray("invalid") << true << true << false;
        QTest::newRow("truncated") << png.left(32) << true << true << false;
        auto invalid = png;
        invalid[16] = 1;
        QTest::newRow("oversized-width") << invalid << true << true << false;
        invalid = png;
        invalid[20] = 1;
        QTest::newRow("oversized-height") << invalid << true << true << false;
        invalid = png;
        for (int i = 16; i < 20; ++i)
            invalid[i] = 0;
        QTest::newRow("zero-width") << invalid << true << true << false;
        invalid = png;
        invalid.resize(::paperbox::limit::MaxStampImageBytes + 1);
        QTest::newRow("oversized-bytes") << invalid << true << true << false;
    }

    void validatesStampImage()
    {
        using namespace paperbox;
        QFETCH(QByteArray, png);
        QFETCH(bool, supplied);
        QFETCH(bool, stamp);
        QFETCH(bool, valid);
        ::paperbox::model::Annotation annotation;
        annotation.subtype = stamp ? ::paperbox::model::AnnotationType::Stamp : ::paperbox::model::AnnotationType::Text;
        if (supplied)
            annotation.extras.stampImage.emplace(png.begin(), png.end());
        QCOMPARE(::paperbox::model::isValidAnnotation(annotation), valid);
        for (const ::paperbox::internal::protocol::RequestPayload& payload :
             { ::paperbox::internal::protocol::RequestPayload(
                   ::paperbox::internal::protocol::AnnotationAddRequest { 0, annotation }),
               ::paperbox::internal::protocol::RequestPayload(::paperbox::internal::protocol::AnnotationModifyRequest {
                   { 0, { "stamp" }, annotation, true } }) }) {
            std::string error;
            const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(
                ::paperbox::internal::protocol::RequestMessage { 1, payload }, &error);
            QVERIFY2(encoded, error.c_str());
            ::paperbox::internal::protocol::RequestMessage decoded;
            QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
            const auto& restored =
                std::holds_alternative<::paperbox::internal::protocol::AnnotationAddRequest>(decoded.payload)
                ? std::get<::paperbox::internal::protocol::AnnotationAddRequest>(decoded.payload).annotation
                : std::get<::paperbox::internal::protocol::AnnotationModifyRequest>(decoded.payload)
                      .mutation.annotation;
            QCOMPARE(restored.extras.stampImage, annotation.extras.stampImage);
            QCOMPARE(::paperbox::model::isValidAnnotation(restored), valid);
        }
    }

    void validatesSignatureEmblem_data()
    {
        using namespace paperbox;
        QTest::addColumn<QByteArray>("png");
        QTest::addColumn<bool>("nativeLogo");
        QTest::addColumn<bool>("valid");
        QImage image(2, 2, QImage::Format_ARGB32);
        image.fill(Qt::blue);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
        QTest::newRow("none") << QByteArray { } << false << true;
        QTest::newRow("native") << QByteArray { } << true << true;
        QTest::newRow("custom") << png << false << true;
        QTest::newRow("both") << png << true << false;
        QTest::newRow("not-png") << QByteArray("not a PNG") << false << false;
        QTest::newRow("truncated-header") << png.left(32) << false << false;
        auto invalid = png;
        invalid[12] = 'X';
        QTest::newRow("wrong-header") << invalid << false << false;
        invalid = png;
        for (int i = 16; i < 20; ++i)
            invalid[i] = 0;
        QTest::newRow("zero-width") << invalid << false << false;
        invalid = png;
        invalid[18] = 4;
        invalid[19] = 1;
        QTest::newRow("oversized-width") << invalid << false << false;
        invalid = png;
        invalid[22] = 4;
        invalid[23] = 1;
        QTest::newRow("oversized-height") << invalid << false << false;
        invalid = png;
        invalid.resize(::paperbox::limit::MaxSignatureEmblemBytes + 1);
        QTest::newRow("oversized-bytes") << invalid << false << false;
    }

    void validatesSignatureEmblem()
    {
        using namespace paperbox;
        QFETCH(QByteArray, png);
        QFETCH(bool, nativeLogo);
        QFETCH(bool, valid);
        ::paperbox::internal::protocol::SignRequest request;
        request.file.transferId = 1;
        request.options.page = 0;
        request.options.rectangle = { 0.1, 0.1, 0.9, 0.9 };
        request.options.appearance.elements =
            nativeLogo ? ::paperbox::model::SignatureElementDefault : ::paperbox::model::SignatureElementSimple;
        request.options.appearance.emblemImage.assign(png.begin(), png.end());
        QCOMPARE(::paperbox::internal::protocol::isValidSignRequest(request), valid);
        if (valid) {
            const ::paperbox::internal::protocol::RequestMessage message { 1, request };
            std::string error;
            const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(message, &error);
            QVERIFY2(bytes, error.c_str());
            ::paperbox::internal::protocol::RequestMessage decoded;
            QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error), error.c_str());
            const auto& appearance =
                std::get<::paperbox::internal::protocol::SignRequest>(decoded.payload).options.appearance;
            QCOMPARE(appearance.elements, request.options.appearance.elements);
            QCOMPARE(appearance.emblemImage, request.options.appearance.emblemImage);
        }
    }

    void inclusiveRenderTiles_data()
    {
        QTest::addColumn<QRect>("tile");
        QTest::addColumn<bool>("valid");
        QTest::newRow("interior") << QRect(10, 20, 30, 40) << true;
        QTest::newRow("right") << QRect(90, 20, 11, 40) << true;
        QTest::newRow("bottom") << QRect(10, 90, 30, 11) << true;
        QTest::newRow("corner") << QRect(90, 90, 11, 11) << true;
        QTest::newRow("excess-right") << QRect(90, 20, 12, 40) << false;
        QTest::newRow("excess-bottom") << QRect(10, 90, 30, 12) << false;
        QTest::newRow("outside") << QRect(100, 20, 1, 40) << false;
        QTest::newRow("outside-bottom") << QRect(20, 100, 40, 1) << false;
        QTest::newRow("negative") << QRect(-1, 20, 30, 40) << false;
        QTest::newRow("negative-top") << QRect(20, -1, 40, 30) << false;
        QTest::newRow("empty") << QRect(10, 20, 0, 40) << false;
        QTest::newRow("overflow-width") << QRect(0, 0, std::numeric_limits<int>::max(), 40) << false;
        QTest::newRow("overflow-height") << QRect(0, 0, 40, std::numeric_limits<int>::max()) << false;
    }

    void inclusiveRenderTiles()
    {
        QFETCH(QRect, tile);
        QFETCH(bool, valid);
        using namespace paperbox::model;
        using namespace ::paperbox::internal::protocol;
        QCOMPARE(isValidRenderRequest({ 0, 100, 100, RenderTile { tile.x(), tile.y(), tile.width(), tile.height() } }),
                 valid);
    }

    void oversizedTiledCanvases_data()
    {
        QTest::addColumn<QSize>("canvas");
        QTest::addColumn<QRect>("tile");
        QTest::addColumn<bool>("valid");
        QTest::newRow("reported") << QSize(94832, 18633) << QRect(53343, 11645, 2964, 1166) << true;
        QTest::newRow("tall") << QSize(18633, 94832) << QRect(11645, 53343, 1166, 2964) << true;
        QTest::newRow("inclusive-corner") << QSize(94832, 18633) << QRect(94831, 18632, 2, 2) << true;
        constexpr int maximum = std::numeric_limits<int>::max();
        QTest::newRow("maximum-width") << QSize(maximum - 1, 1) << QRect(maximum - 2, 0, 2, 1) << true;
        QTest::newRow("maximum-height") << QSize(1, maximum - 1) << QRect(0, maximum - 2, 1, 2) << true;
        QTest::newRow("overflow-width") << QSize(maximum, 100) << QRect(0, 0, 1, 1) << false;
        QTest::newRow("overflow-height") << QSize(100, maximum) << QRect(0, 0, 1, 1) << false;
        QTest::newRow("zero") << QSize(0, 100) << QRect(0, 0, 1, 1) << false;
        QTest::newRow("negative") << QSize(-1, 100) << QRect(0, 0, 1, 1) << false;
        QTest::newRow("outside") << QSize(94832, 18633) << QRect(94832, 0, 1, 1) << false;
    }

    void oversizedTiledCanvases()
    {
        QFETCH(QSize, canvas);
        QFETCH(QRect, tile);
        QFETCH(bool, valid);
        using namespace ::paperbox;
        const ::paperbox::internal::protocol::RenderRequest request {
            0,
            canvas.width(),
            canvas.height(),
            ::paperbox::model::RenderTile { tile.x(), tile.y(), tile.width(), tile.height() }
        };
        QCOMPARE(::paperbox::internal::protocol::isValidRenderRequest(request), valid);
        if (!valid)
            return;

        const auto fitted = worker::runtime::fitRenderRequestToFrameBudget(request);
        QVERIFY(::paperbox::model::isValidRenderDimensions(fitted.request.width, fitted.request.height, true));
        QVERIFY(::paperbox::internal::protocol::isValidRenderRequest(fitted.request));
        QVERIFY(fitted.request.tile);
        const auto& scaled = *fitted.request.tile;
        QCOMPARE(scaled.width, static_cast<int>(fitted.frameWidth));
        QCOMPARE(scaled.height, static_cast<int>(fitted.frameHeight));
        QVERIFY(sizeof(::paperbox::internal::ipc::FrameBufferHeader) + fitted.frameDataBytes
                <= ::paperbox::limit::MaxSharedFrameBytes);
        // Rounding, including a subpixel edge tile, may move the origin by a pixel.
        QVERIFY(std::abs(static_cast<long double>(scaled.x) / fitted.request.width
                         - static_cast<long double>(tile.x()) / canvas.width())
                <= 2.0L / fitted.request.width);
        QVERIFY(std::abs(static_cast<long double>(scaled.y) / fitted.request.height
                         - static_cast<long double>(tile.y()) / canvas.height())
                <= 2.0L / fitted.request.height);
    }

    void renderRequestsFitSharedFrameBudget()
    {
        using namespace ::paperbox;

        const ::paperbox::internal::protocol::RenderRequest withinBudget { 1, 8'000, 4'000, std::nullopt };
        const auto unchanged = worker::runtime::fitRenderRequestToFrameBudget(withinBudget);
        QCOMPARE(unchanged.request.width, withinBudget.width);
        QCOMPARE(unchanged.request.height, withinBudget.height);
        QCOMPARE(unchanged.frameDataBytes, std::uint64_t(8'000) * 4'000 * 4U);

        const ::paperbox::internal::protocol::RenderRequest fullPage { 2, 16'384, 16'384, std::nullopt };
        const auto fullFallback = worker::runtime::fitRenderRequestToFrameBudget(fullPage);
        QVERIFY(fullFallback.frameWidth < static_cast<std::uint32_t>(fullPage.width));
        QVERIFY(fullFallback.frameWidth > 0);
        QVERIFY(fullFallback.frameHeight > 0);
        QCOMPARE(fullFallback.request.width, static_cast<std::int32_t>(fullFallback.frameWidth));
        QCOMPARE(fullFallback.request.height, static_cast<std::int32_t>(fullFallback.frameHeight));
        QVERIFY(sizeof(::paperbox::internal::ipc::FrameBufferHeader) + fullFallback.frameDataBytes
                <= ::paperbox::limit::MaxSharedFrameBytes);

        const ::paperbox::internal::protocol::RenderRequest tiled {
            3, 2'000'000, 1'000'000, ::paperbox::model::RenderTile { 500'000, 250'000, 500'000, 500'000 }
        };
        const auto tileFallback = worker::runtime::fitRenderRequestToFrameBudget(tiled);
        QVERIFY(tileFallback.frameWidth < static_cast<std::uint32_t>(tiled.tile->width));
        QVERIFY(tileFallback.request.tile);
        const auto& scaledTile = *tileFallback.request.tile;
        QVERIFY(::paperbox::model::isValidRenderTile(tileFallback.request.width,
                                                     tileFallback.request.height,
                                                     scaledTile.x,
                                                     scaledTile.y,
                                                     scaledTile.width,
                                                     scaledTile.height));
        QCOMPARE(scaledTile.width, static_cast<std::int32_t>(tileFallback.frameWidth));
        QCOMPARE(scaledTile.height, static_cast<std::int32_t>(tileFallback.frameHeight));
        QVERIFY(sizeof(::paperbox::internal::ipc::FrameBufferHeader) + tileFallback.frameDataBytes
                <= ::paperbox::limit::MaxSharedFrameBytes);
        const auto tileXError = static_cast<std::int64_t>(tiled.tile->x) * tileFallback.request.width
            - static_cast<std::int64_t>(scaledTile.x) * tiled.width;
        const auto tileYError = static_cast<std::int64_t>(tiled.tile->y) * tileFallback.request.height
            - static_cast<std::int64_t>(scaledTile.y) * tiled.height;
        QVERIFY(tileXError >= -tiled.width && tileXError <= tiled.width);
        QVERIFY(tileYError >= -tiled.height && tileYError <= tiled.height);

        const ::paperbox::internal::protocol::RenderRequest extremeTile {
            4,
            ::paperbox::limit::MaxTiledRenderDimension,
            ::paperbox::limit::MaxTiledRenderDimension,
            ::paperbox::model::RenderTile {
                0, 0, ::paperbox::limit::MaxTiledRenderDimension, ::paperbox::limit::MaxTiledRenderDimension }
        };
        const auto extremeFallback = worker::runtime::fitRenderRequestToFrameBudget(extremeTile);
        QVERIFY(extremeFallback.frameWidth < static_cast<std::uint32_t>(extremeTile.tile->width));
        QVERIFY(sizeof(::paperbox::internal::ipc::FrameBufferHeader) + extremeFallback.frameDataBytes
                <= ::paperbox::limit::MaxSharedFrameBytes);

        const ::paperbox::internal::protocol::RenderRequest inclusive {
            0, 60'000, 60'000, ::paperbox::model::RenderTile { 30'000, 30'000, 30'001, 30'001 }
        };
        const auto inclusiveFallback = worker::runtime::fitRenderRequestToFrameBudget(inclusive);
        QVERIFY(::paperbox::internal::protocol::isValidRenderRequest(inclusiveFallback.request));
        QVERIFY(sizeof(::paperbox::internal::ipc::FrameBufferHeader) + inclusiveFallback.frameDataBytes
                <= ::paperbox::limit::MaxSharedFrameBytes);
    }

    void sharedEditableAnnotationWhitelistIsStable()
    {
        using ::paperbox::model::AnnotationType;
        using ::paperbox::model::isEditableAnnotationType;

        struct Case {
            AnnotationType type;
            bool editable;
        };

        static constexpr Case cases[] = {
            { AnnotationType::Text, true },      { AnnotationType::FreeText, true },
            { AnnotationType::Line, true },      { AnnotationType::Square, true },
            { AnnotationType::Circle, true },    { AnnotationType::Polygon, true },
            { AnnotationType::PolyLine, true },  { AnnotationType::Highlight, true },
            { AnnotationType::Underline, true }, { AnnotationType::Squiggly, true },
            { AnnotationType::StrikeOut, true }, { AnnotationType::Stamp, true },
            { AnnotationType::Caret, true },     { AnnotationType::Ink, true },
            { AnnotationType::Link, false },     { AnnotationType::Redact, false },
            { AnnotationType::Popup, false },    { AnnotationType::FileAttachment, false },
            { AnnotationType::Widget, false },   { AnnotationType::Unknown, false },
        };
        for (const Case& value : cases)
            QCOMPARE(isEditableAnnotationType(value.type), value.editable);
    }

    void sharedNormalizedUserSpaceConversionsAreInverses()
    {
        using ::paperbox::model::normalizedToUserSpace;
        using ::paperbox::model::Point;
        using ::paperbox::model::userSpaceToNormalized;
        const auto near = [](double a, double b) {
            return std::abs(a - b) < 1e-9;
        };

        // Normalized (0.1, 0.2) on a 200x100 page flips Y to 80.
        const Point user = normalizedToUserSpace({ 0.1, 0.2 }, 200, 100);
        QVERIFY(near(user.x, 20.0));
        QVERIFY(near(user.y, 80.0));

        const Point round = userSpaceToNormalized(user, 200, 100);
        QVERIFY(near(round.x, 0.1));
        QVERIFY(near(round.y, 0.2));

        // Out-of-range user-space points clamp into the normalized frame.
        const Point clamped = userSpaceToNormalized({ -50, 200 }, 200, 100);
        QVERIFY(near(clamped.x, 0.0));
        QVERIFY(near(clamped.y, 0.0));

        // A degenerate page extent yields zero rather than an infinity.
        const Point degenerate = userSpaceToNormalized({ 10, 10 }, 0, 0);
        QVERIFY(near(degenerate.x, 0.0));
        QVERIFY(near(degenerate.y, 0.0));
    }
};

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    TestNativeWorkerTypes test;
    return QTest::qExec(&test, argc, argv);
}

#include "native_types.moc"
