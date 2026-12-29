// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/types.hpp"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " #condition "\n";                                                             \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

namespace {

using namespace paperbox;
using namespace paperbox::model;
using namespace paperbox::internal::protocol;
namespace Debug = paperbox::internal::ipc::debug;

bool hasColor(const std::string& text)
{
    return text.find("\033[") != std::string::npos;
}

bool checkRequest(const RequestMessage& message, std::string_view tag, std::string_view fragment = { })
{
    const auto plain = Debug::request(message, false);
    if (!plain.starts_with("[" + std::string(tag) + "] id=" + std::to_string(message.id))) {
        std::cerr << "request header mismatch: " << plain << '\n';
        return false;
    }
    if (!fragment.empty() && plain.find(fragment) == std::string::npos) {
        std::cerr << "request fragment missing: " << fragment << " in " << plain << '\n';
        return false;
    }
    const auto colored = Debug::request(message, true);
    return colored.find(tag) != std::string::npos && hasColor(colored);
}

bool checkResponse(const ResponseMessage& message, std::string_view tag, std::string_view fragment = { })
{
    const auto plain = Debug::response(message, false);
    if (!plain.starts_with("[" + std::string(tag) + "] id=" + std::to_string(message.id))) {
        std::cerr << "response header mismatch: " << plain << '\n';
        return false;
    }
    if (!fragment.empty() && plain.find(fragment) == std::string::npos) {
        std::cerr << "response fragment missing: " << fragment << " in " << plain << '\n';
        return false;
    }
    const auto colored = Debug::response(message, true);
    return colored.find(tag) != std::string::npos && hasColor(colored);
}

bool checkNotification(const NotificationMessage& message, std::string_view tag, std::string_view fragment = { })
{
    const auto plain = Debug::notification(message, false);
    if (!plain.starts_with("[" + std::string(tag) + "]")) {
        std::cerr << "notification header mismatch: " << plain << '\n';
        return false;
    }
    if (!fragment.empty() && plain.find(fragment) == std::string::npos) {
        std::cerr << "notification fragment missing: " << fragment << " in " << plain << '\n';
        return false;
    }
    const auto colored = Debug::notification(message, true);
    return colored.find(tag) != std::string::npos && hasColor(colored);
}

Annotation makeDebugAnnotation()
{
    Annotation annotation;
    annotation.subtype = AnnotationType::FreeText;
    annotation.uuid = "uuid";
    annotation.x0 = 0.1;
    annotation.y0 = 0.2;
    annotation.x1 = 0.3;
    annotation.y1 = 0.4;
    annotation.contents = "contents";
    annotation.author = "Author";
    annotation.creationDate = { true, 1234 };
    annotation.modificationDate = { false, 0 };
    annotation.color = 0x11223344U;
    annotation.flags = 7;
    annotation.nativeIndex = 2;
    annotation.pdfObjectNumber = 9;
    annotation.handle = "annotation-handle";
    annotation.extras.points = { { 0.1, 0.2 } };
    annotation.extras.quads = { Quad { { 0.1, 0.2 }, { 0.3, 0.2 }, { 0.3, 0.4 }, { 0.1, 0.4 } } };
    annotation.extras.inkPaths = { { { 0.5, 0.6 } } };
    annotation.extras.callout = { { 0.7, 0.8 } };
    annotation.extras.style.appearance.emplace();
    annotation.extras.style.appearance->icon = "Comment";
    annotation.extras.style.borderWidth = 1.5;
    annotation.extras.caretSymbolP = true;
    annotation.extras.extension.emplace("a", Value { std::monostate { } });
    annotation.extras.extension.emplace("b", Value { true });
    annotation.extras.extension.emplace("i", Value { std::int64_t { -3 } });
    annotation.extras.extension.emplace("d", Value { 2.75 });
    annotation.extras.extension.emplace("s", Value { std::string { "text" } });
    annotation.extras.extension.emplace("bytes", Value { Value::Bytes { 1, 2 } });
    annotation.extras.extension.emplace(
        "array", Value { Value::Array { Value { std::string { "one" } }, Value { std::string { "two" } } } });
    Value::Object object;
    object.emplace("inner", Value { std::int64_t { 5 } });
    annotation.extras.extension.emplace("object", Value { std::move(object) });
    annotation.extras.stampImage = std::vector<std::uint8_t> { 7, 8, 9 };
    return annotation;
}

Link makeDebugLink()
{
    Link link;
    link.left = 0.1;
    link.top = 0.2;
    link.right = 0.3;
    link.bottom = 0.4;
    link.target.external = true;
    link.target.uri = "https://example.com";
    link.target.viewport.page = 2;
    link.target.viewport.normalizedX = 0.25;
    link.target.viewport.normalizedY = 0.75;
    link.target.viewport.coordinateMask = 3;
    link.target.valid = true;
    return link;
}

int verifyRequestFormatting()
{
    CHECK(checkRequest(RequestMessage { 1, PingRequest { "compat" } }, "ping", "compat=\"compat\""));
    CHECK(
        checkRequest(RequestMessage { 2, OpenRequest { { 7 }, "display.pdf", "secret", DocumentType::Epub, { 1, 2 } } },
                     "open",
                     "transfer=7 displayName=\"display.pdf\" password=\"[redacted]\""));

    CHECK(checkRequest(RequestMessage { 3, CloseRequest { } }, "close"));

    RenderRequest defaultRender;
    CHECK(checkRequest(RequestMessage { 4, defaultRender }, "render", "page=-1 width=0 height=0"));
    const auto defaultRenderText = Debug::request(RequestMessage { 4, defaultRender }, false);
    CHECK(defaultRenderText.find("linkGeneration") == std::string::npos
          && defaultRenderText.find("cancelTransfer") == std::string::npos
          && defaultRenderText.find("tile") == std::string::npos);

    RenderRequest fullRender;
    fullRender.page = 2;
    fullRender.width = 100;
    fullRender.height = 200;
    fullRender.tile = RenderTile { 1, 2, 30, 40 };
    fullRender.cancelTransferId = 8;
    fullRender.includeLinks = true;
    fullRender.generation = 9;
    CHECK(checkRequest(RequestMessage { 5, fullRender },
                       "render",
                       "page=2 width=100 height=200 linkGeneration=9 cancelTransfer=8 tile=\"[1,2,30,40]\""));

    CHECK(checkRequest(RequestMessage { 6, ResolveLinkRequest { "uri", 12 } }, "resolve-link", "generation=12"));
    CHECK(checkRequest(RequestMessage { 7, ReleaseFrameSlotRequest { 5, 6 } }, "release-frame-slot", "slot=5 lease=6"));
    CHECK(checkRequest(RequestMessage { 8, TextBoxesRequest { 2, 72.5, 96, true } },
                       "text-boxes",
                       "page=2 dpiX=72.5 dpiY=96 skipAnnots=1"));
    CHECK(checkRequest(RequestMessage { 9, OcrPageRequest { { 3 }, 2, 150, "eng" } },
                       "ocr-page",
                       "transfer=3 page=2 dpi=150 language=\"eng\""));
    CHECK(checkRequest(RequestMessage { 10, OcrResultRequest { 44 } }, "ocr-result", "job=44"));
    CHECK(checkRequest(RequestMessage { 11, CancelOcrJobsRequest { } }, "cancel-ocr"));
    CHECK(checkRequest(RequestMessage { 12, MetadataRequest { { } } }, "metadata", "keys=0"));
    CHECK(checkRequest(RequestMessage { 13, MetadataRequest { { "author", "title" } } },
                       "metadata",
                       "keys=2 key=\"author\" key=\"title\""));
    CHECK(checkRequest(RequestMessage { 14, SynopsisRequest { true } }, "synopsis"));
    CHECK(checkRequest(RequestMessage { 15, LayersRequest { } }, "layers"));
    CHECK(checkRequest(
        RequestMessage { 16, SetLayerRequest { 9, 3, true } }, "set-layer", "generation=9 id=3 selected=1"));
    CHECK(checkRequest(RequestMessage { 17, FontsRequest { 4 } }, "fonts", "page=4"));
    CHECK(checkRequest(RequestMessage { 18, EmbeddedFilesRequest { } }, "embedded-files"));

    const auto annotation = makeDebugAnnotation();
    CHECK(checkRequest(RequestMessage { 19, AnnotationAddRequest { 1, annotation } },
                       "annotation-add",
                       "page=1 annotation={subtype=2 stampImageBytes=3 uuid=\"uuid\""));
    CHECK(checkRequest(RequestMessage { 20, AnnotationModifyRequest { { 2, { "modify-handle" }, annotation, false } } },
                       "annotation-modify",
                       "page=2 handle=\"modify-handle\" appearanceChanged=0 annotation="));
    CHECK(checkRequest(RequestMessage { 21, AnnotationRemoveRequest { 3, { "remove-handle" } } },
                       "annotation-remove",
                       "page=3 handle=\"remove-handle\""));

    DocumentSettings settings;
    settings.graphicsAntialiasing = 3;
    settings.textAntialiasing = 4;
    settings.imageQuality = 5;
    settings.interpolateImages = false;
    settings.overprintSimulation = true;
    settings.idleTrimAggressiveness = 2;
    settings.epub.fontSize = 14;
    settings.epub.pageSize = EpubPageSize::A5;
    settings.epub.fontFamily = EpubFontFamily::Serif;
    settings.epub.customCssBase64 = "abc";
    CHECK(checkRequest(RequestMessage { 22, SettingsRequest { settings } },
                       "settings",
                       "graphicsAA=3 textAA=4 imageQuality=5 interpolate=0 overprint=1 idleTrim=2 "
                       "epubFontSize=14 epubPageSize="
                       "\x01"
                       " epubFontFamily="
                       "\x01"
                       " epubCustomCssBase64Bytes=3"));
    CHECK(checkRequest(RequestMessage { 23, OutputFormatsRequest { } }, "output-formats"));
    CHECK(checkRequest(
        RequestMessage {
            24, ExportRequest { { 7 }, { 8 }, { "pdf", ExportProfileId::SourceWithReferences, { 2, 0 }, 8 }, true } },
        "export",
        "outputTransfer=7 inputTransfer=8 format=\"pdf\" profile=5 flags=8 pages=2 asynchronous=1"));

    SignOptions signOptions;
    signOptions.page = 2;
    signOptions.rectangle = { 0.1, 0.2, 0.3, 0.4 };
    signOptions.certificateNickname = "cert";
    signOptions.existingFieldObjectNumber = 45;
    signOptions.appearance.elements = 0x7F;
    signOptions.appearance.reason = "reason";
    signOptions.appearance.location = "location";
    signOptions.appearance.signingEpochSeconds = 123;
    signOptions.appearance.signingDisplayDate = "date";
    signOptions.appearance.backgroundImage = { 1, 2 };
    CHECK(
        checkRequest(RequestMessage { 25, SignRequest { { 6 }, signOptions } },
                     "sign",
                     "transfer=6 page=2 existingField=45 rect=[0.1,0.2,0.3,0.4] certificate=\"cert\" elements=\"0x7f\" "
                     "reason=\"reason\" location=\"location\" hasBackground=1 signingEpoch=123 displayDate=\"date\""));

    CmsResult outcome;
    outcome.result = SigningResult::Success;
    outcome.details = "details";
    outcome.cms = { 0, 127, 255 };
    CHECK(checkRequest(
        RequestMessage { 26, SignReply { 41, "nonce", outcome } }, "sign-reply", "job=41 nonce=\"nonce\" result=0"));

    CHECK(checkRequest(RequestMessage { 27, FormUpdateRequest { "handle", FormTextValue { "secret" } } },
                       "form-update",
                       "handle=\"handle\" type=text len=6 value=[redacted]"));
    CHECK(checkRequest(RequestMessage { 28, FormUpdateRequest { "handle", FormCheckValue { true } } },
                       "form-update",
                       "type=check checked=1"));
    CHECK(checkRequest(RequestMessage { 29, FormUpdateRequest { "handle", FormChoiceSelection { { 1, 2 } } } },
                       "form-update",
                       "type=choice-selection count=2"));
    CHECK(checkRequest(RequestMessage { 30, FormUpdateRequest { "handle", FormChoiceCustomText { "custom" } } },
                       "form-update",
                       "type=choice-custom-text len=6 value=[redacted]"));
    CHECK(checkRequest(
        RequestMessage { 31, FormResetRequest { "reset-handle" } }, "form-reset", "handle=\"reset-handle\""));
    CHECK(checkRequest(RequestMessage { 32, FormButtonClickRequest { "click-handle" } },
                       "form-button-click",
                       "handle=\"click-handle\""));

    return 0;
}

int verifyResponseFormatting()
{
    CHECK(checkResponse(ResponseMessage { 1, std::monostate { }, { } }, "ok", "success"));
    CHECK(
        checkResponse(ResponseMessage { 2, std::monostate { }, Error { ErrorCode::NotFound, "open", "missing file" } },
                      "error",
                      "code=3 operation=\"open\" message=\"missing file\""));
    CHECK(checkResponse(ResponseMessage { 3, OpenResponse { { }, 4, { 1, 2 } }, { } }, "open", "pages=0"));

    PageInfo page;
    page.number = 1;
    CHECK(checkResponse(ResponseMessage { 4, OpenResponse { { page }, 4, { } }, { } }, "open", "pages=1"));

    RenderFrame frame;
    frame.transferId = 11;
    frame.slotId = 12;
    frame.leaseId = 13;
    frame.width = 640;
    frame.height = 480;
    frame.stride = 2560;
    frame.format = PixelFormatRgba8888;
    CHECK(checkResponse(ResponseMessage { 5, RenderResponse { frame, std::nullopt }, { } },
                        "render",
                        "frame={transfer=11 slot=12 lease=13 width=640 height=480 stride=2560 format=1}"));
    CHECK(checkResponse(
        ResponseMessage { 6, RenderResponse { frame, RenderLinks { 5, { makeDebugLink() }, "link err" } }, { } },
        "render",
        "links=1 linkError=\"link err\""));

    ResolvedLink target;
    target.external = true;
    target.uri = "https://example.com";
    target.viewport.page = 3;
    target.valid = true;
    CHECK(checkResponse(ResponseMessage { 7, ResolveLinkResponse { target }, { } }, "resolve-link", "valid=1 page=3"));
    CHECK(checkResponse(ResponseMessage { 8, JobResponse { 55 }, { } }, "job", "job=55"));
    CHECK(checkResponse(ResponseMessage { 9, TextBoxesResponse { { TextBox { "a", 0, 0, 1, 1, false } } }, { } },
                        "text-boxes",
                        "count=1"));
    CHECK(checkResponse(
        ResponseMessage { 10, OcrResponse { OcrResult { OcrStatus::Success, { } } }, { } }, "ocr", "status=0 boxes=0"));

    MetadataResponse metadataReply;
    metadataReply.metadata.pageCount = 4;
    metadataReply.metadata.mimeType = "application/pdf";
    CHECK(
        checkResponse(ResponseMessage { 11, metadataReply, { } }, "metadata", "pageCount=4 mime=\"application/pdf\""));
    metadataReply.metadata.values.emplace("author", "Alice");
    metadataReply.metadata.values.emplace("title", "Example");
    CHECK(checkResponse(
        ResponseMessage { 12, metadataReply, { } }, "metadata", "\"author\"=\"Alice\" \"title\"=\"Example\""));
    CHECK(checkResponse(
        ResponseMessage {
            13, LayersResponse { 9, { LayerEntry { 1, 0, "Layer", LayerType::Label, true, false } } }, { } },
        "layers",
        "generation=9 entries=1"));
    CHECK(checkResponse(ResponseMessage { 14, OutlineResponse { { OutlineNode { "Root", true, { }, { } } } }, { } },
                        "outline",
                        "count=1"));

    CHECK(checkResponse(ResponseMessage { 15, FontsResponse { { } }, { } }, "fonts", "count=0"));
    CHECK(checkResponse(
        ResponseMessage {
            16,
            FontsResponse { { Font { "Arial", "arial.ttf", FontType::TrueType, FontEmbedType::FullyEmbedded } } },
            { } },
        "fonts",
        "{name=\"Arial\" file=\"arial.ttf\" type=5 embed=2}"));
    CHECK(checkResponse(ResponseMessage { 17, EmbeddedFilesResponse { { } }, { } }, "embedded-files", "count=0"));
    CHECK(checkResponse(
        ResponseMessage { 18,
                          EmbeddedFilesResponse { { EmbeddedFile {
                              "file.bin", "description", 12, { true, 1 }, { false, 0 }, { 1, 2 }, true } } },
                          { } },
        "embedded-files",
        "{name=\"file.bin\" description=\"description\" size=12 tooLarge=1 dataBytes=2}"));
    CHECK(checkResponse(ResponseMessage { 19, AnnotationResponse { "annotation-handle" }, { } },
                        "annotation",
                        "handle=\"annotation-handle\""));
    CHECK(checkResponse(ResponseMessage { 20, OutputFormatsResponse { { } }, { } }, "sign", "formats=0"));
    OutputFormatInfo format;
    format.id = "pdf";
    format.profiles = { ExportProfile { ExportProfileId::Print } };
    CHECK(checkResponse(
        ResponseMessage { 21, OutputFormatsResponse { { format } }, { } }, "sign", "format={id=\"pdf\" profiles=1}"));

    PingResponse ping;
    ping.compat = "phase-1";
    ping.pid = 42;
    ping.engineVersion = "mupdf";
    ping.systemMuPdf = true;
    ping.sandbox = { "linux",
                     "hardened",
                     { ProtectionStatus {
                         "linux.seccomp", ProtectionCategory::Syscall, ProtectionState::Enforced, true, "1.0", "ok" } },
                     { "diagnostic" } };
    CHECK(
        checkResponse(ResponseMessage { 22, ping, { } },
                      "ping",
                      "compat=\"phase-1\" pid=42 engine=\"mupdf\" systemMuPdf=1 sandbox={platform=\"linux\" "
                      "profile=\"hardened\" isolation=full protection={id=\"linux.seccomp\" state=enforced required=1} "
                      "diagnostic=\"diagnostic\"}"));
    CHECK(checkResponse(ResponseMessage { 23, SignResponse { SigningResult::Success, "signed" }, { } },
                        "sign",
                        "result=0 details=\"signed\""));
    CHECK(checkResponse(
        ResponseMessage {
            24, FormUpdateResponse { { FormFieldState { "handle", FormTextValue { "value" } } }, { 0, 2 } }, { } },
        "form-update",
        "fields=1 pages=2"));

    return 0;
}

int verifyNotificationFormatting()
{
    CHECK(checkNotification(NotificationMessage { signal::OcrDoneEvent { 31, 2 } }, "ocr-done", "job=31 page=2"));
    CHECK(
        checkNotification(NotificationMessage { PageLinksNotification { 5, { PageLinks { 1, { } } }, true, "error" } },
                          "page-links",
                          "generation=5 pages=1"));
    SigningInput signingInput;
    signingInput.certificateNickname = "cert";
    signingInput.digest[0] = 1;
    CHECK(checkNotification(NotificationMessage { SignInput { 41, "nonce", signingInput } },
                            "sign-input",
                            "job=41 nonce=\"nonce\" certificate=\"cert\""));
    CHECK(checkNotification(
        NotificationMessage { signal::ExportProgressEvent { 42, 4, 8, ExportPhase::CreatingPages, "error" } },
        "export-progress",
        "job=42 completed=4 total=8 phase=0 error=\"error\""));
    return 0;
}

int verifyPageFormatting()
{
    PageInfo page;
    page.number = 5;
    page.geometry.widthPoints = 612;
    page.geometry.heightPoints = 792;
    page.geometry.duration = 1.5;
    page.annotations = { makeDebugAnnotation(), Annotation { } };
    Value deep { std::monostate { } };
    for (int depth = 0; depth < 18; ++depth)
        deep = Value { Value::Array { std::move(deep) } };
    page.annotations.back().extras.extension.emplace("deep", std::move(deep));

    SignatureField signature;
    signature.partialName = "sig";
    signature.signerName = "Alice";
    signature.signatureStatus = SignatureStatus::Valid;
    signature.certificateStatus = CertificateStatus::Trusted;
    signature.left = 0.1;
    signature.top = 0.2;
    signature.right = 0.3;
    signature.bottom = 0.4;
    signature.byteRange = { 0, 1, 2, 3 };
    signature.cmsSignature = { 1, 2 };
    signature.signedField = true;
    page.signatureFields = { signature };
    page.links = { makeDebugLink() };

    FormField form;
    form.handle = "form-handle";
    form.type = FormFieldType::Text;
    form.fullyQualifiedName = "form.name";
    form.rectangle = { 0.1, 0.2, 0.3, 0.4 };
    form.readOnly = true;
    form.text = "secret";
    form.checked = true;
    page.formFields = { form };

    std::ostringstream out;
    Debug::detail::page(out, page);
    const auto text = out.str();
    CHECK(text.starts_with("{number=5 geometry=[612,792,1.5] annotations=2 signatures=1 links=1 formFields=1"));
    CHECK(
        text.find("annotation={subtype=2 stampImageBytes=3 uuid=\"uuid\" rect=[0.1,0.2,0.3,0.4] contents=\"contents\" "
                  "author=\"Author\" created=1234 modified=invalid color=287454020 flags=7 native=2 object=9 "
                  "handle=\"annotation-handle\" extras={points=1 quads=1 inkPaths=1 callout=1 icon=\"Comment\" "
                  "borderWidth=1.5 extension={")
        != std::string::npos);
    CHECK(text.find("\"a\":null") != std::string::npos);
    CHECK(text.find("\"b\":1") != std::string::npos);
    CHECK(text.find("\"i\":-3") != std::string::npos);
    CHECK(text.find("\"d\":2.75") != std::string::npos);
    CHECK(text.find("\"s\":\"text\"") != std::string::npos);
    CHECK(text.find("\"bytes\":<bytes=2>") != std::string::npos);
    CHECK(text.find("\"array\":[\"one\",\"two\"]") != std::string::npos);
    CHECK(text.find("\"object\":{\"inner\":5}") != std::string::npos);
    CHECK(text.find("<depth-limit>") != std::string::npos);
    CHECK(text.find("annotation={subtype=0 uuid=\"\"") != std::string::npos);
    CHECK(text.find("signature={name=\"sig\" signer=\"Alice\" status=1 certStatus=1 rect=[0.1,0.2,0.3,0.4] "
                    "byteRange=4 cmsBytes=2 signed=1}")
          != std::string::npos);
    CHECK(text.find("link= rect=[0.1,0.2,0.3,0.4] target={external=1 uri=\"https://example.com\" page=2 x=0.25 y=0.75 "
                    "coordinateMask="
                    "\x03"
                    " valid=1}")
          != std::string::npos);
    CHECK(text.find("formField={handle=\"form-handle\" type=0 name=\"form.name\" rect=[0.1,0.2,0.3,0.4] "
                    "readOnly=1 textLen=6 value=\"[redacted]\" checked=1}")
          != std::string::npos);

    std::ostringstream emptyOut;
    Debug::detail::page(emptyOut, PageInfo { });
    CHECK(emptyOut.str() == "{number=0 geometry=[0,0,-1] annotations=0 signatures=0 links=0 formFields=0}");
    return 0;
}

} // namespace

int main()
{
    if (verifyRequestFormatting() != 0)
        return 1;
    if (verifyResponseFormatting() != 0)
        return 1;
    if (verifyNotificationFormatting() != 0)
        return 1;
    if (verifyPageFormatting() != 0)
        return 1;
    return 0;
}
