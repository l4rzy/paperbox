// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "capi/internal.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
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

template <class T> struct Owned {
    T value { };

    Owned() = default;
    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;

    ~Owned() { paperbox::capi::clear(&value); }
};

bool sameText(std::string_view expected, paperbox_string actual)
{
    return actual.length == expected.size()
        && (expected.empty() || (actual.data && std::string_view(actual.data, actual.length) == expected));
}

bool sameBytes(std::initializer_list<std::uint8_t> expected, paperbox_bytes actual)
{
    return actual.length == expected.size()
        && (expected.size() == 0 || (actual.data && std::equal(expected.begin(), expected.end(), actual.data)));
}

bool near(double actual, double expected)
{
    return std::abs(actual - expected) < 1e-9;
}

template <class Fn> bool throwsInvalidInput(Fn&& fn, std::string_view expectedMessage = { })
{
    try {
        fn();
    } catch (const paperbox::capi::InvalidInput& failure) {
        return expectedMessage.empty() || std::string_view(failure.what()) == expectedMessage;
    } catch (...) {
        return false;
    }
    return false;
}

paperbox_string_list ownedStrings(std::initializer_list<std::string_view> values)
{
    if (values.size() == 0)
        return { };
    auto list = paperbox_string_list { paperbox::capi::allocArray<paperbox_string>(values.size()), values.size() };
    std::size_t index = 0;
    for (const auto value : values)
        list.items[index++] = paperbox::capi::toCString(value);
    return list;
}

paperbox_i32_list ownedInts(std::initializer_list<std::int32_t> values)
{
    if (values.size() == 0)
        return { };
    auto list = paperbox_i32_list { paperbox::capi::allocArray<std::int32_t>(values.size()), values.size() };
    std::copy(values.begin(), values.end(), list.items);
    return list;
}

paperbox_string borrowedString(std::string_view value)
{
    return { value.empty() ? nullptr : const_cast<char*>(value.data()), value.size() };
}

struct TempDirectory {
    std::filesystem::path path;

    ~TempDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

const paperbox_value_object_entry* findEntry(const paperbox_value_object_list& list, std::string_view key)
{
    for (std::size_t index = 0; index < list.length; ++index) {
        if (sameText(key, list.items[index].key))
            return &list.items[index];
    }
    return nullptr;
}

const paperbox_metadata_entry* findMetadataEntry(const paperbox_metadata_entry_list& list, std::string_view key)
{
    for (std::size_t index = 0; index < list.length; ++index) {
        if (sameText(key, list.items[index].key))
            return &list.items[index];
    }
    return nullptr;
}

Annotation makeRichAnnotation()
{
    Annotation annotation;
    annotation.subtype = AnnotationType::Highlight;
    annotation.uuid = "annotation-uuid";
    annotation.x0 = 0.1;
    annotation.y0 = 0.2;
    annotation.x1 = 0.7;
    annotation.y1 = 0.8;
    annotation.contents = "annotation text";
    annotation.author = "Alice";
    annotation.creationDate = { true, 1700000000123 };
    annotation.modificationDate = { false, 0 };
    annotation.color = 0x80FF5500U;
    annotation.flags = 0x105;
    annotation.nativeIndex = 4;
    annotation.pdfObjectNumber = 17;
    annotation.handle = "annotation-handle";

    auto& extras = annotation.extras;
    extras.points = { { 0.1, 0.2 }, { 0.3, 0.4 } };
    extras.quads = { Quad { { 0.1, 0.2 }, { 0.3, 0.2 }, { 0.3, 0.4 }, { 0.1, 0.4 } } };
    extras.inkPaths = { { { 0.5, 0.6 }, { 0.7, 0.8 } } };
    extras.callout = { { 0.9, 1.0 } };
    extras.style.appearance = AnnotationAppearance {
        .icon = "Comment",
        .fontName = "Helvetica",
        .fontSize = 12.5,
        .textColor = 0xFF112233U,
        .borderWidth = 2.5,
        .alignment = 3,
    };
    extras.style.borderWidth = 1.25;
    extras.style.interiorColor = 0x33AABBCCU;
    extras.style.intent = AnnotationIntent::FreeTextCallout;
    extras.style.firstLineEnding = AnnotationLineEnding::OpenArrow;
    extras.style.lastLineEnding = AnnotationLineEnding::ClosedArrow;
    extras.style.closed = true;
    extras.caretSymbolP = true;
    extras.extension.emplace("null", Value { std::monostate { } });
    extras.extension.emplace("bool", Value { true });
    extras.extension.emplace("integer", Value { std::int64_t { -42 } });
    extras.extension.emplace("double", Value { 2.5 });
    extras.extension.emplace("string", Value { std::string { "hello" } });
    extras.extension.emplace("bytes", Value { Value::Bytes { 1, 2, 3 } });
    extras.extension.emplace("array",
                             Value { Value::Array { Value { std::monostate { } },
                                                    Value { std::string { "x" } },
                                                    Value { std::int64_t { 7 } } } });
    Value::Object object;
    object.emplace("nested", Value { std::int64_t { 9 } });
    object.emplace("flag", Value { false });
    extras.extension.emplace("object", Value { std::move(object) });
    extras.extension.emplace("empty-array", Value { Value::Array { } });
    extras.extension.emplace("empty-object", Value { Value::Object { } });
    extras.stampImage = std::vector<std::uint8_t> { 9, 8, 7 };
    return annotation;
}

Certificate makeRichCertificate()
{
    Certificate certificate;
    certificate.null = false;
    certificate.version = 3;
    certificate.serialNumber = { 1, 2 };
    certificate.issuerCommonName = "issuer-cn";
    certificate.issuerDistinguishedName = "issuer-dn";
    certificate.issuerEmail = "issuer@example.com";
    certificate.issuerOrganization = "issuer-org";
    certificate.subjectCommonName = "subject-cn";
    certificate.subjectDistinguishedName = "subject-dn";
    certificate.subjectEmail = "subject@example.com";
    certificate.subjectOrganization = "subject-org";
    certificate.nickname = "certificate-nickname";
    certificate.validityStart = { true, 1000 };
    certificate.validityEnd = { true, 2000 };
    certificate.keyUsage = 0x80;
    certificate.publicKey = { 3, 4 };
    certificate.publicKeyType = static_cast<std::int32_t>(PublicKeyAlgorithm::Rsa);
    certificate.publicKeyStrength = 2048;
    certificate.selfSigned = true;
    certificate.der = { 5, 6 };
    return certificate;
}

SignatureField makeRichSignatureField()
{
    SignatureField field;
    field.page = 1;
    field.objectNumber = 18;
    field.partialName = "signature-partial";
    field.fullyQualifiedName = "form.signature";
    field.readOnly = true;
    field.visible = true;
    field.signerName = "Alice Signer";
    field.signerSubjectDn = "CN=Alice";
    field.reason = "Approved";
    field.location = "Winnipeg";
    field.signingTime = { true, 3000 };
    field.subFilter = "adbe.pkcs7.detached";
    field.left = 0.2;
    field.top = 0.3;
    field.right = 0.6;
    field.bottom = 0.5;
    field.signatureStatus = SignatureStatus::Valid;
    field.certificateStatus = CertificateStatus::Trusted;
    field.certificateStatusAtSigningTime = CertificateStatus::Trusted;
    field.certificateStatusCurrent = CertificateStatus::UntrustedIssuer;
    field.certificateValidationTime = { true, 4000 };
    field.hasTrustedTimestamp = true;
    field.hashAlgorithm = HashAlgorithm::Sha256;
    field.certificate = makeRichCertificate();
    field.byteRange = { 0, 100, 120, 50 };
    field.cmsSignature = { 7, 8 };
    field.signsTotalDocument = true;
    field.signedField = true;
    return field;
}

Link makeRichLink()
{
    Link link;
    link.left = 0.1;
    link.top = 0.2;
    link.right = 0.3;
    link.bottom = 0.4;
    link.target.external = true;
    link.target.uri = "https://example.com";
    link.target.viewport.page = 3;
    link.target.viewport.normalizedX = 0.25;
    link.target.viewport.normalizedY = 0.75;
    link.target.viewport.coordinateMask = 3;
    link.target.valid = true;
    return link;
}

FormField makeRichFormField()
{
    FormField field;
    field.handle = "form-handle";
    field.page = 2;
    field.pdfObjectNumber = 20;
    field.fieldObjectNumber = 21;
    field.type = FormFieldType::ComboBox;
    field.partialName = "field-partial";
    field.uiName = "Field UI";
    field.fullyQualifiedName = "form.field";
    field.groupName = "field-group";
    field.rectangle = { 0.1, 0.2, 0.3, 0.4 };
    field.readOnly = true;
    field.visible = true;
    field.printable = true;
    field.text = "field text";
    field.maximumLength = 64;
    field.multiline = true;
    field.password = true;
    field.formatHint = "format hint";
    field.checked = true;
    field.onState = "On";
    field.noToggleToOff = true;
    field.radiosInUnison = true;
    field.buttonCaption = "Go";
    field.pushButtonAction = FormPushButtonAction::JavaScript;
    field.choices = { "one", "two" };
    field.exportValues = { "1", "2" };
    field.currentChoices = { 1 };
    field.editableCombo = true;
    field.multiSelect = true;
    return field;
}

int verifyPrimitiveHelpers()
{
    Owned<paperbox_string> emptyText;
    emptyText.value = paperbox::capi::toCString({ });
    CHECK(emptyText.value.data == nullptr && emptyText.value.length == 0);

    Owned<paperbox_string> text;
    text.value = paperbox::capi::toCString("hello");
    CHECK(sameText("hello", text.value));
    CHECK(text.value.data[text.value.length] == '\0');

    Owned<paperbox_bytes> emptyBytes;
    emptyBytes.value = paperbox::capi::toCBytes({ });
    CHECK(emptyBytes.value.data == nullptr && emptyBytes.value.length == 0);

    Owned<paperbox_bytes> bytes;
    const std::array<std::uint8_t, 3> byteSource { 1, 2, 3 };
    bytes.value = paperbox::capi::toCBytes(byteSource);
    CHECK(sameBytes({ 1, 2, 3 }, bytes.value));

    CHECK(paperbox::capi::fromCString({ }).empty());
    CHECK(paperbox::capi::fromCString({ "abc", 3 }) == "abc");
    CHECK(throwsInvalidInput([] { (void)paperbox::capi::fromCString({ nullptr, 1 }); }, "string data is null"));
    CHECK(paperbox::capi::fromCBytes({ }).empty());
    CHECK(paperbox::capi::fromCBytes({ bytes.value.data, bytes.value.length })
          == std::vector<std::uint8_t>({ 1, 2, 3 }));
    CHECK(throwsInvalidInput([] { (void)paperbox::capi::fromCBytes({ nullptr, 1 }); }, "byte buffer data is null"));
    CHECK(std::string_view(paperbox::capi::requireCString("ok", "name")) == "ok");
    CHECK(throwsInvalidInput([] { (void)paperbox::capi::requireCString(nullptr, "name"); }, "name is null"));

    CHECK(paperbox::capi::allocArray<int>(0) == nullptr);
    int* allocated = paperbox::capi::allocArray<int>(3);
    CHECK(allocated != nullptr);
    CHECK(allocated[0] == 0 && allocated[1] == 0 && allocated[2] == 0);
    std::free(allocated);
    constexpr auto tooMany = std::numeric_limits<std::size_t>::max() / sizeof(paperbox_string) + 1;
    bool overflowThrew = false;
    try {
        (void)paperbox::capi::allocArray<paperbox_string>(tooMany);
    } catch (const std::bad_alloc&) {
        overflowThrew = true;
    }
    CHECK(overflowThrew);

    struct StatusCase {
        ErrorCode code;
        paperbox_status status;
    };

    constexpr std::array statusCases {
        StatusCase { ErrorCode::InvalidRequest, PAPERBOX_STATUS_INVALID_REQUEST },
        StatusCase { ErrorCode::NotOpen, PAPERBOX_STATUS_NOT_OPEN },
        StatusCase { ErrorCode::PermissionDenied, PAPERBOX_STATUS_PERMISSION_DENIED },
        StatusCase { ErrorCode::NotFound, PAPERBOX_STATUS_NOT_FOUND },
        StatusCase { ErrorCode::ResourceLimit, PAPERBOX_STATUS_RESOURCE_LIMIT },
        StatusCase { ErrorCode::Cancelled, PAPERBOX_STATUS_CANCELLED },
        StatusCase { ErrorCode::Unavailable, PAPERBOX_STATUS_UNAVAILABLE },
        StatusCase { ErrorCode::Internal, PAPERBOX_STATUS_INTERNAL },
        StatusCase { ErrorCode::PasswordRequired, PAPERBOX_STATUS_PASSWORD_REQUIRED },
        StatusCase { ErrorCode::Io, PAPERBOX_STATUS_IO },
        StatusCase { ErrorCode::StaleDocument, PAPERBOX_STATUS_STALE_DOCUMENT },
        StatusCase { static_cast<ErrorCode>(0xFFFF), PAPERBOX_STATUS_INTERNAL },
    };
    for (const auto& row : statusCases)
        CHECK(paperbox::capi::toStatus(row.code) == row.status);

    paperbox::capi::setError(nullptr, PAPERBOX_STATUS_IO, "ignored");
    Owned<paperbox_error> error;
    paperbox::capi::setError(&error.value, PAPERBOX_STATUS_IO, "first");
    CHECK(error.value.code == PAPERBOX_STATUS_IO && sameText("first", error.value.message));
    paperbox::capi::setError(&error.value, PAPERBOX_STATUS_NOT_FOUND, "second");
    CHECK(error.value.code == PAPERBOX_STATUS_NOT_FOUND && sameText("second", error.value.message));
    paperbox::capi::clear(&error.value);
    CHECK(error.value.code == PAPERBOX_STATUS_OK && error.value.message.data == nullptr);
    paperbox::capi::clear(&error.value);

    return 0;
}

int verifyCatchingHelpers()
{
    paperbox_error error { };
    paperbox_string out { };
    CHECK(paperbox::capi::callWithOut(
              &error, &out, [](paperbox_string& result) { result = paperbox::capi::toCString("ok"); })
          == PAPERBOX_STATUS_OK);
    CHECK(sameText("ok", out));
    paperbox::capi::clear(&out);

    CHECK(paperbox::capi::callWithOut(&error, static_cast<paperbox_string*>(nullptr), [](paperbox_string&) { })
          == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST && sameText("output pointer is null", error.message));

    auto status = paperbox::capi::callWithOut(&error, &out, [](paperbox_string& result) {
        result = paperbox::capi::toCString("temporary");
        throw paperbox::capi::CppOperationError(ErrorCode::NotFound, "missing item");
    });
    CHECK(status == PAPERBOX_STATUS_NOT_FOUND);
    CHECK(error.code == PAPERBOX_STATUS_NOT_FOUND && sameText("missing item", error.message));
    CHECK(out.data == nullptr && out.length == 0);

    status = paperbox::capi::callWithOut(
        &error, &out, [](paperbox_string&) { throw paperbox::capi::InvalidInput("bad input"); });
    CHECK(status == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST && sameText("bad input", error.message));

    status = paperbox::capi::callWithOut(&error, &out, [](paperbox_string&) { throw std::runtime_error("runtime"); });
    CHECK(status == PAPERBOX_STATUS_INTERNAL);
    CHECK(error.code == PAPERBOX_STATUS_INTERNAL && sameText("runtime", error.message));

    status = paperbox::capi::callWithOut(&error, &out, [](paperbox_string&) { throw 7; });
    CHECK(status == PAPERBOX_STATUS_INTERNAL);
    CHECK(error.code == PAPERBOX_STATUS_INTERNAL && sameText("unknown native exception", error.message));

    CHECK(paperbox::capi::callWithOut(
              nullptr, &out, [](paperbox_string& result) { result = paperbox::capi::toCString("without error"); })
          == PAPERBOX_STATUS_OK);
    CHECK(sameText("without error", out));
    paperbox::capi::clear(&out);

    CHECK(paperbox::capi::callStatus(&error, [] { }) == PAPERBOX_STATUS_OK);
    CHECK(paperbox::capi::callStatus(&error, [] { throw paperbox::capi::InvalidInput("status input"); })
          == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(sameText("status input", error.message));

    bool present = true;
    CHECK(paperbox::capi::callWithOptionalOut(&error,
                                              &present,
                                              &out,
                                              [](bool& hasValue, paperbox_string& result) {
                                                  hasValue = true;
                                                  result = paperbox::capi::toCString("optional");
                                              })
          == PAPERBOX_STATUS_OK);
    CHECK(present && sameText("optional", out));
    paperbox::capi::clear(&out);

    CHECK(paperbox::capi::callWithOptionalOut(&error, nullptr, &out, [](bool&, paperbox_string&) { })
          == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST && sameText("optional output pointer is null", error.message));
    CHECK(paperbox::capi::callWithOptionalOut(
              &error, &present, static_cast<paperbox_string*>(nullptr), [](bool&, paperbox_string&) { })
          == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(paperbox::capi::callWithOptionalOut(&error,
                                              &present,
                                              &out,
                                              [](bool&, paperbox_string& result) {
                                                  result = paperbox::capi::toCString("optional failure");
                                                  throw paperbox::capi::InvalidInput("optional input");
                                              })
          == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(!present && out.data == nullptr && out.length == 0);
    paperbox::capi::clear(&error);

    auto unwrapped = paperbox::capi::unwrap(paperbox::Result<int> { 42 });
    CHECK(unwrapped == 42);
    bool unwrapThrew = false;
    try {
        (void)paperbox::capi::unwrap(
            paperbox::Result<int> { std::unexpect, paperbox::OperationError { ErrorCode::StaleDocument, "stale" } });
    } catch (const paperbox::capi::CppOperationError& failure) {
        unwrapThrew = failure.code() == ErrorCode::StaleDocument && std::string_view(failure.what()) == "stale";
    }
    CHECK(unwrapThrew);
    paperbox::capi::unwrap(paperbox::Result<void> { });
    unwrapThrew = false;
    try {
        paperbox::capi::unwrap(
            paperbox::Result<void> { std::unexpect, paperbox::OperationError { ErrorCode::Io, "io failed" } });
    } catch (const paperbox::capi::CppOperationError& failure) {
        unwrapThrew = failure.code() == ErrorCode::Io && std::string_view(failure.what()) == "io failed";
    }
    CHECK(unwrapThrew);

    return 0;
}

int verifyDefaultsAndCacheHelpers()
{
    const auto launch = paperbox_launch_options_default();
    CHECK(launch.binary.data == nullptr && launch.tess_data_directories.items == nullptr);
    CHECK(paperbox_open_options_default().type == PAPERBOX_DOCUMENT_TYPE_PDF);
    CHECK(paperbox_page_render_request_default().page == 0);

    const auto epub = paperbox_epub_layout_settings_default();
    CHECK(epub.font_size == 11 && epub.line_spacing == PAPERBOX_EPUB_LINE_SPACING_NORMAL);
    CHECK(epub.page_size == PAPERBOX_EPUB_PAGE_SIZE_B5 && epub.font_family == PAPERBOX_EPUB_FONT_FAMILY_DEFAULT);
    CHECK(!epub.ignore_builtin_css && epub.custom_css_base64.data == nullptr);

    const auto settings = paperbox_document_settings_default();
    CHECK(settings.graphics_antialiasing == 8 && settings.text_antialiasing == 8);
    CHECK(settings.image_quality == 0 && settings.interpolate_images);
    CHECK(settings.memory_cache_bytes == 64LL * 1024LL * 1024LL);
    CHECK(settings.idle_trim_aggressiveness == PAPERBOX_IDLE_TRIM_BALANCED);
    CHECK(settings.paper_color_rgb == 0xFFFFFFU && settings.epub.font_size == 11);
    CHECK(!settings.form_javascript_enabled && !settings.overprint_simulation);
    CHECK(settings.document_theme == PAPERBOX_DOCUMENT_THEME_DEFAULT);

    const auto appearance = paperbox_annotation_appearance_default();
    CHECK(appearance.icon.data == nullptr && appearance.font_name.data == nullptr);
    const auto style = paperbox_annotation_style_default();
    CHECK(!style.has_appearance && !style.has_border_width && !style.has_intent);
    const auto extras = paperbox_annotation_extras_default();
    CHECK(extras.points.items == nullptr && !extras.caret_symbol_p && !extras.has_stamp_image);
    const auto annotation = paperbox_annotation_default();
    CHECK(annotation.subtype == PAPERBOX_ANNOTATION_TYPE_TEXT);
    CHECK(annotation.color == 0xFFFFFFFFU && annotation.flags == 0);
    CHECK(annotation.native_index == -1 && annotation.pdf_object_number == -1);

    const auto profile = paperbox_export_profile_default();
    CHECK(profile.id == PAPERBOX_EXPORT_PROFILE_ID_INVALID);
    CHECK(profile.representation == PAPERBOX_EXPORT_REPRESENTATION_NATIVE);
    CHECK(profile.content == PAPERBOX_EXPORT_CONTENT_LIVE_DOCUMENT && profile.synchronous && !profile.asynchronous);
    const auto exportOptions = paperbox_export_options_default();
    CHECK(exportOptions.profile_id == PAPERBOX_EXPORT_PROFILE_ID_INVALID && exportOptions.pages.items == nullptr);
    const auto layer = paperbox_set_layer_request_default();
    CHECK(layer.generation == 0 && layer.id == -1 && !layer.selected);

    const auto signature = paperbox_signature_appearance_default();
    CHECK(signature.elements == 0x7FU && signature.reason.data == nullptr && signature.background_image.data == nullptr);
    const auto sign = paperbox_sign_options_default();
    CHECK(sign.page == -1 && sign.existing_field_object_number == -1 && sign.appearance.elements == 0x7FU);

    CHECK(paperbox_form_text_value_default().text.data == nullptr);
    CHECK(!paperbox_form_check_value_default().checked);
    CHECK(paperbox_form_choice_selection_default().selected_indices.items == nullptr);
    CHECK(paperbox_form_choice_custom_text_default().text.data == nullptr);
    const auto formValue = paperbox_form_value_default();
    CHECK(formValue.kind == PAPERBOX_FORM_VALUE_KIND_TEXT && formValue.data.text.text.data == nullptr);
    const auto update = paperbox_form_update_request_default();
    CHECK(update.handle.data == nullptr && update.value.kind == PAPERBOX_FORM_VALUE_KIND_TEXT);
    CHECK(paperbox_form_reset_request_default().handle.data == nullptr);
    CHECK(paperbox_form_button_click_request_default().handle.data == nullptr);

    CHECK(paperbox_is_editable_annotation_type(PAPERBOX_ANNOTATION_TYPE_TEXT));
    CHECK(!paperbox_is_editable_annotation_type(PAPERBOX_ANNOTATION_TYPE_LINK));
    CHECK(paperbox_annotation_flag_value(PAPERBOX_ANNOTATION_FLAG_LOCKED_CONTENTS) == 1 << 9);
    CHECK(paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_EPUB));
    CHECK(paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_KINDLE));
    CHECK(!paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_XPS));

    Owned<paperbox_string> mime;
    Owned<paperbox_error> error;
    CHECK(paperbox_document_type_to_mime(PAPERBOX_DOCUMENT_TYPE_XPS, &mime.value, &error.value)
          == PAPERBOX_STATUS_OK);
    CHECK(sameText("application/vnd.ms-xpsdocument", mime.value));
    CHECK(paperbox_document_type_from_mime("application/xps") == PAPERBOX_DOCUMENT_TYPE_XPS);
    CHECK(paperbox_is_valid_epub_custom_css_base64("YQ==", 4));
    CHECK(!paperbox_is_valid_epub_custom_css_base64(nullptr, 1));

    int32_t red = -1, green = -1, blue = -1;
    paperbox_theme_split_rgb(0x112233U, nullptr, &green, &blue);
    CHECK(green == 0x22 && blue == 0x33);
    paperbox_theme_split_rgb(0x445566U, &red, nullptr, nullptr);
    CHECK(red == 0x44);

    paperbox_layer_entry layers[2] { };
    layers[0].id = 0;
    layers[0].name = borrowedString("Parent");
    layers[1].id = 1;
    layers[1].depth = 1;
    layers[1].name = borrowedString("Child");
    layers[1].type = PAPERBOX_LAYER_TYPE_CHECK_BOX;
    layers[1].selected = true;
    paperbox_layers_response layerResponse { };
    layerResponse.generation = 1;
    layerResponse.entries = { layers, 2 };
    CHECK(paperbox_is_valid_layers_response(&layerResponse));
    CHECK(!paperbox_is_valid_layers_response(nullptr));
    layers[0].name = { nullptr, 1 };
    CHECK(!paperbox_is_valid_layers_response(&layerResponse));

    paperbox_protection_status protection { };
    protection.id = borrowedString("linux.seccomp");
    protection.category = PAPERBOX_PROTECTION_CATEGORY_SYSCALL;
    protection.state = PAPERBOX_PROTECTION_STATE_ENFORCED;
    protection.required = true;
    protection.version = borrowedString("1");
    protection.diagnostic = borrowedString("ok");
    paperbox_sandbox_status sandbox { };
    sandbox.platform = borrowedString("linux");
    sandbox.profile = borrowedString("strict");
    sandbox.protections = { &protection, 1 };
    CHECK(paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(!paperbox_sandbox_status_is_partially_active(&sandbox));
    CHECK(!paperbox_sandbox_status_is_fully_hardened(nullptr));
    CHECK(!paperbox_sandbox_status_is_partially_active(nullptr));
    protection.state = PAPERBOX_PROTECTION_STATE_FAILED;
    CHECK(!paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(!paperbox_sandbox_status_is_partially_active(&sandbox));
    paperbox_protection_status protections[2] { protection, protection };
    protections[1].state = PAPERBOX_PROTECTION_STATE_ENFORCED;
    sandbox.protections = { protections, 2 };
    CHECK(paperbox_sandbox_status_is_partially_active(&sandbox));
    protections[0].id = { nullptr, 1 };
    CHECK(!paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(!paperbox_sandbox_status_is_partially_active(&sandbox));

    paperbox_export_profile nativeProfile { };
    nativeProfile.id = PAPERBOX_EXPORT_PROFILE_ID_NATIVE;
    nativeProfile.supported_flags = PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS;
    nativeProfile.includes_unsaved_changes = true;
    nativeProfile.synchronous = true;
    paperbox_export_profile profiles[] = { nativeProfile };
    paperbox_output_format_info format { };
    format.id = borrowedString("pdf");
    format.mime_type = borrowedString("application/pdf");
    format.profiles = { profiles, 1 };
    paperbox_output_format_list formats { &format, 1 };
    auto options = paperbox_export_options_default();
    options.format_id = borrowedString("pdf");
    options.profile_id = PAPERBOX_EXPORT_PROFILE_ID_NATIVE;
    options.flags = PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS;
    paperbox_export_profile found { };
    CHECK(paperbox_find_export_profile(&formats, &options, false, 1, &found, &error.value)
          == PAPERBOX_STATUS_OK);
    CHECK(found.id == PAPERBOX_EXPORT_PROFILE_ID_NATIVE && found.includes_unsaved_changes);
    paperbox_error_clear(&error.value);
    CHECK(paperbox_find_export_profile(&formats, &options, true, 1, &found, &error.value)
          == PAPERBOX_STATUS_NOT_FOUND);
    CHECK(error.value.code == PAPERBOX_STATUS_NOT_FOUND && error.value.message.length != 0);
    paperbox_error_clear(&error.value);
    CHECK(paperbox_find_export_profile(&formats, &options, false, 1, nullptr, &error.value)
          == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error.value);
    CHECK(paperbox_find_export_profile(nullptr, &options, false, 1, &found, &error.value)
          == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error.value);
    CHECK(paperbox_find_export_profile(&formats, nullptr, false, 1, &found, &error.value)
          == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error.value);
    options.profile_id = PAPERBOX_EXPORT_PROFILE_ID_PRINT;
    CHECK(paperbox_find_export_profile(&formats, &options, false, 1, &found, &error.value)
          == PAPERBOX_STATUS_NOT_FOUND);
    paperbox_error_clear(&error.value);
    options.profile_id = PAPERBOX_EXPORT_PROFILE_ID_NATIVE;
    options.flags = PAPERBOX_EXPORT_FLAG_PAGE_SELECTION;
    CHECK(paperbox_find_export_profile(&formats, &options, false, 1, &found, &error.value)
          == PAPERBOX_STATUS_NOT_FOUND);
    paperbox_error_clear(&error.value);

    TempDirectory cacheDirectory { std::filesystem::temp_directory_path() / "paperbox-capi-internal-cache" };
    std::error_code ignored;
    std::filesystem::remove_all(cacheDirectory.path, ignored);
    CHECK(std::filesystem::create_directories(cacheDirectory.path));
    const auto root = cacheDirectory.path.string();
    const paperbox_text_box stored { borrowedString("cached text"), 0.1, 0.2, 0.7, 0.8, true };
    paperbox_text_box_list loaded { };
    CHECK(!paperbox_load_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, nullptr));
    CHECK(!paperbox_load_cached_ocr(root.c_str(), nullptr, 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(!paperbox_load_cached_ocr(root.c_str(), "hash", 0, nullptr, PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(!paperbox_store_cached_ocr(root.c_str(), nullptr, 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &stored, 1));
    CHECK(!paperbox_store_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, nullptr, 1));
    CHECK(paperbox_store_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &stored, 1));
    CHECK(paperbox_load_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(loaded.length == 1U && sameText("cached text", loaded.items[0].text));
    CHECK(near(loaded.items[0].left, 0.1) && near(loaded.items[0].bottom, 0.8));
    CHECK(!loaded.items[0].end_of_line);

    const auto usage = paperbox_measure_cache_usage(root.c_str());
    CHECK(usage.errors == 0 && usage.ocr_bytes > 0);
    const paperbox_cache_usage totals { 1, 2, 3, 0 };
    CHECK(paperbox_cache_usage_total_bytes(&totals) == 6U);
    CHECK(paperbox_cache_usage_total_bytes(nullptr) == 0U);
    CHECK(paperbox_clear_caches(root.c_str(), PAPERBOX_CACHE_KIND_PDF_TOC).errors == 0);
    CHECK(paperbox_clear_caches(root.c_str(), PAPERBOX_CACHE_KIND_EPUB_ACCELERATOR).errors == 0);
    const auto cleared = paperbox_clear_caches(root.c_str(), PAPERBOX_CACHE_KIND_OCR);
    CHECK(cleared.errors == 0 && cleared.files_removed > 0);
    CHECK(!paperbox_load_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(loaded.length == 0U && loaded.items == nullptr);

    CHECK(paperbox_store_cached_ocr(root.c_str(), "hash", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &stored, 1));
    const auto cutoff = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count()
        + 60'000;
    const auto pruned = paperbox_prune_caches(root.c_str(), cutoff);
    CHECK(pruned.errors == 0 && pruned.files_removed > 0);
    CHECK(paperbox_clear_caches(root.c_str(), PAPERBOX_CACHE_KIND_ALL).errors == 0);
    CHECK(paperbox_clear_caches(root.c_str(), static_cast<paperbox_cache_kind>(99)).errors == 0);

    std::ostringstream logs;
    auto* originalBuffer = std::clog.rdbuf(logs.rdbuf());
    paperbox_log_write(PAPERBOX_LOG_LEVEL_CRITICAL, "component", "critical message");
    paperbox_log_write(PAPERBOX_LOG_LEVEL_WARNING, nullptr, nullptr);
    paperbox_log_write(PAPERBOX_LOG_LEVEL_DEBUG, "debugger", "debug message");
    paperbox_log_write(static_cast<paperbox_log_level>(99), "ignored", "ignored");
    std::clog.rdbuf(originalBuffer);
    const auto logText = logs.str();
    CHECK(logText.find("[critical] [component] critical message") != std::string::npos);
    CHECK(logText.find("[warning] [] ") != std::string::npos);
    CHECK(logText.find("[debug] [debugger] debug message") != std::string::npos);
    CHECK(logText.find("ignored") == std::string::npos);

    return 0;
}

int verifyOpenedDocumentConversion()
{
    const auto richAnnotation = makeRichAnnotation();
    PageInfo page;
    page.number = 2;
    page.geometry.widthPoints = 612;
    page.geometry.heightPoints = 792;
    page.geometry.duration = 1.5;
    page.geometry.label = "Page 1";
    page.annotations = { richAnnotation, Annotation { } };
    page.signatureFields = { makeRichSignatureField(), SignatureField { } };
    page.links = { makeRichLink() };
    page.formFields = { makeRichFormField(), FormField { } };

    OpenedDocument document;
    document.documentEpoch = 0x123456789ULL;
    document.pages = { page, PageInfo { } };

    Owned<paperbox_opened_document> converted;
    paperbox::capi::toC(document, converted.value);
    CHECK(converted.value.document_epoch == document.documentEpoch);
    CHECK(converted.value.pages.length == 2U);

    const auto& cpage = converted.value.pages.items[0];
    CHECK(cpage.number == 2);
    CHECK(near(cpage.geometry.width_points, 612));
    CHECK(near(cpage.geometry.height_points, 792));
    CHECK(near(cpage.geometry.duration, 1.5));
    CHECK(sameText("Page 1", cpage.geometry.label));
    CHECK(cpage.annotations.length == 2U);
    CHECK(cpage.signature_fields.length == 2U);
    CHECK(cpage.links.length == 1U);
    CHECK(cpage.form_fields.length == 2U);

    const auto& annotation = cpage.annotations.items[0];
    CHECK(annotation.subtype == PAPERBOX_ANNOTATION_TYPE_HIGHLIGHT);
    CHECK(sameText(richAnnotation.uuid, annotation.uuid));
    CHECK(near(annotation.x0, 0.1) && near(annotation.y0, 0.2));
    CHECK(near(annotation.x1, 0.7) && near(annotation.y1, 0.8));
    CHECK(sameText(richAnnotation.contents, annotation.contents));
    CHECK(sameText(richAnnotation.author, annotation.author));
    CHECK(annotation.creation_date.valid && annotation.creation_date.unix_milliseconds == 1700000000123);
    CHECK(!annotation.modification_date.valid && annotation.modification_date.unix_milliseconds == 0);
    CHECK(annotation.color == 0x80FF5500U && annotation.flags == 0x105);
    CHECK(annotation.native_index == 4 && annotation.pdf_object_number == 17);
    CHECK(sameText(richAnnotation.handle, annotation.handle));
    CHECK(annotation.extras.points.length == 2U);
    CHECK(near(annotation.extras.points.items[1].x, 0.3));
    CHECK(annotation.extras.quads.length == 1U);
    CHECK(near(annotation.extras.quads.items[0].lower_right.y, 0.4));
    CHECK(annotation.extras.ink_paths.length == 1U && annotation.extras.ink_paths.items[0].length == 2U);
    CHECK(near(annotation.extras.ink_paths.items[0].items[1].y, 0.8));
    CHECK(annotation.extras.callout.length == 1U && near(annotation.extras.callout.items[0].x, 0.9));
    CHECK(annotation.extras.style.has_appearance);
    CHECK(sameText("Comment", annotation.extras.style.appearance.icon));
    CHECK(sameText("Helvetica", annotation.extras.style.appearance.font_name));
    CHECK(near(annotation.extras.style.appearance.font_size, 12.5));
    CHECK(annotation.extras.style.appearance.text_color == 0xFF112233U);
    CHECK(annotation.extras.style.has_border_width && near(annotation.extras.style.border_width, 1.25));
    CHECK(annotation.extras.style.has_interior_color && annotation.extras.style.interior_color == 0x33AABBCCU);
    CHECK(annotation.extras.style.has_intent
          && annotation.extras.style.intent == PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_CALLOUT);
    CHECK(annotation.extras.style.has_first_line_ending
          && annotation.extras.style.first_line_ending == PAPERBOX_ANNOTATION_LINE_ENDING_OPEN_ARROW);
    CHECK(annotation.extras.style.has_last_line_ending
          && annotation.extras.style.last_line_ending == PAPERBOX_ANNOTATION_LINE_ENDING_CLOSED_ARROW);
    CHECK(annotation.extras.style.has_closed && annotation.extras.style.closed);
    CHECK(annotation.extras.caret_symbol_p);
    CHECK(annotation.extras.extension.length == richAnnotation.extras.extension.size());
    CHECK(annotation.extras.has_stamp_image && sameBytes({ 9, 8, 7 }, annotation.extras.stamp_image));

    const auto* nullEntry = findEntry(annotation.extras.extension, "null");
    CHECK(nullEntry != nullptr && nullEntry->value.kind == PAPERBOX_VALUE_KIND_NULL);
    const auto* boolEntry = findEntry(annotation.extras.extension, "bool");
    CHECK(boolEntry != nullptr && boolEntry->value.kind == PAPERBOX_VALUE_KIND_BOOL && boolEntry->value.data.boolean);
    const auto* integerEntry = findEntry(annotation.extras.extension, "integer");
    CHECK(integerEntry != nullptr && integerEntry->value.kind == PAPERBOX_VALUE_KIND_INTEGER
          && integerEntry->value.data.integer == -42);
    const auto* doubleEntry = findEntry(annotation.extras.extension, "double");
    CHECK(doubleEntry != nullptr && doubleEntry->value.kind == PAPERBOX_VALUE_KIND_DOUBLE
          && near(doubleEntry->value.data.number, 2.5));
    const auto* stringEntry = findEntry(annotation.extras.extension, "string");
    CHECK(stringEntry != nullptr && stringEntry->value.kind == PAPERBOX_VALUE_KIND_STRING
          && sameText("hello", stringEntry->value.data.string));
    const auto* bytesEntry = findEntry(annotation.extras.extension, "bytes");
    CHECK(bytesEntry != nullptr && bytesEntry->value.kind == PAPERBOX_VALUE_KIND_BYTES
          && sameBytes({ 1, 2, 3 }, bytesEntry->value.data.bytes));
    const auto* arrayEntry = findEntry(annotation.extras.extension, "array");
    CHECK(arrayEntry != nullptr && arrayEntry->value.kind == PAPERBOX_VALUE_KIND_ARRAY
          && arrayEntry->value.data.array.length == 3U && arrayEntry->value.data.array.items[2].data.integer == 7);
    const auto* objectEntry = findEntry(annotation.extras.extension, "object");
    CHECK(objectEntry != nullptr && objectEntry->value.kind == PAPERBOX_VALUE_KIND_OBJECT
          && objectEntry->value.data.object.length == 2U);
    const auto* emptyArrayEntry = findEntry(annotation.extras.extension, "empty-array");
    CHECK(emptyArrayEntry != nullptr && emptyArrayEntry->value.kind == PAPERBOX_VALUE_KIND_ARRAY
          && emptyArrayEntry->value.data.array.items == nullptr);
    const auto* emptyObjectEntry = findEntry(annotation.extras.extension, "empty-object");
    CHECK(emptyObjectEntry != nullptr && emptyObjectEntry->value.kind == PAPERBOX_VALUE_KIND_OBJECT
          && emptyObjectEntry->value.data.object.items == nullptr);

    const auto& minimalAnnotation = cpage.annotations.items[1];
    CHECK(!minimalAnnotation.extras.style.has_appearance);
    CHECK(!minimalAnnotation.extras.style.has_border_width);
    CHECK(!minimalAnnotation.extras.style.has_interior_color);
    CHECK(!minimalAnnotation.extras.style.has_intent);
    CHECK(!minimalAnnotation.extras.style.has_first_line_ending);
    CHECK(!minimalAnnotation.extras.style.has_last_line_ending);
    CHECK(!minimalAnnotation.extras.style.has_closed);
    CHECK(minimalAnnotation.extras.points.items == nullptr);
    CHECK(minimalAnnotation.extras.quads.items == nullptr);
    CHECK(minimalAnnotation.extras.ink_paths.items == nullptr);
    CHECK(minimalAnnotation.extras.callout.items == nullptr);
    CHECK(minimalAnnotation.extras.extension.items == nullptr);
    CHECK(!minimalAnnotation.extras.has_stamp_image && minimalAnnotation.extras.stamp_image.data == nullptr);
    CHECK(minimalAnnotation.uuid.data == nullptr && minimalAnnotation.contents.data == nullptr);

    const auto roundTripAnnotation = paperbox::capi::fromC(annotation);
    CHECK(roundTripAnnotation.subtype == richAnnotation.subtype);
    CHECK(roundTripAnnotation.uuid == richAnnotation.uuid);
    CHECK(near(roundTripAnnotation.x0, richAnnotation.x0) && near(roundTripAnnotation.y1, richAnnotation.y1));
    CHECK(roundTripAnnotation.contents == richAnnotation.contents
          && roundTripAnnotation.author == richAnnotation.author);
    CHECK(roundTripAnnotation.creationDate.valid == richAnnotation.creationDate.valid);
    CHECK(roundTripAnnotation.creationDate.unixMilliseconds == richAnnotation.creationDate.unixMilliseconds);
    CHECK(roundTripAnnotation.color == richAnnotation.color && roundTripAnnotation.flags == richAnnotation.flags);
    CHECK(roundTripAnnotation.nativeIndex == richAnnotation.nativeIndex);
    CHECK(roundTripAnnotation.pdfObjectNumber == richAnnotation.pdfObjectNumber);
    CHECK(roundTripAnnotation.handle == richAnnotation.handle);
    CHECK(roundTripAnnotation.extras.points.size() == 2U && near(roundTripAnnotation.extras.points[1].y, 0.4));
    CHECK(roundTripAnnotation.extras.quads.size() == 1U);
    CHECK(roundTripAnnotation.extras.inkPaths.size() == 1U && roundTripAnnotation.extras.inkPaths[0].size() == 2U);
    CHECK(roundTripAnnotation.extras.callout.size() == 1U && near(roundTripAnnotation.extras.callout[0].y, 1.0));
    CHECK(roundTripAnnotation.extras.style.appearance.has_value());
    CHECK(roundTripAnnotation.extras.style.appearance->icon == "Comment");
    CHECK(roundTripAnnotation.extras.style.borderWidth.has_value()
          && near(*roundTripAnnotation.extras.style.borderWidth, 1.25));
    CHECK(roundTripAnnotation.extras.style.interiorColor == std::optional<std::uint32_t>(0x33AABBCCU));
    CHECK(roundTripAnnotation.extras.style.intent == AnnotationIntent::FreeTextCallout);
    CHECK(roundTripAnnotation.extras.style.firstLineEnding == AnnotationLineEnding::OpenArrow);
    CHECK(roundTripAnnotation.extras.style.lastLineEnding == AnnotationLineEnding::ClosedArrow);
    CHECK(roundTripAnnotation.extras.style.closed == std::optional<bool>(true));
    CHECK(roundTripAnnotation.extras.caretSymbolP);
    CHECK(roundTripAnnotation.extras.stampImage.has_value()
          && *roundTripAnnotation.extras.stampImage == std::vector<std::uint8_t>({ 9, 8, 7 }));
    const auto& roundTripExtension = roundTripAnnotation.extras.extension;
    CHECK(std::holds_alternative<std::monostate>(roundTripExtension.at("null").data));
    CHECK(std::get<bool>(roundTripExtension.at("bool").data));
    CHECK(std::get<std::int64_t>(roundTripExtension.at("integer").data) == -42);
    CHECK(near(std::get<double>(roundTripExtension.at("double").data), 2.5));
    CHECK(std::get<std::string>(roundTripExtension.at("string").data) == "hello");
    CHECK(std::get<Value::Bytes>(roundTripExtension.at("bytes").data) == Value::Bytes({ 1, 2, 3 }));
    CHECK(std::get<Value::Array>(roundTripExtension.at("array").data).size() == 3U);
    CHECK(std::get<std::int64_t>(std::get<Value::Object>(roundTripExtension.at("object").data).at("nested").data) == 9);
    CHECK(std::get<Value::Array>(roundTripExtension.at("empty-array").data).empty());
    CHECK(std::get<Value::Object>(roundTripExtension.at("empty-object").data).empty());

    const auto minimalRoundTrip = paperbox::capi::fromC(minimalAnnotation);
    CHECK(!minimalRoundTrip.extras.style.appearance.has_value());
    CHECK(!minimalRoundTrip.extras.stampImage.has_value());
    CHECK(minimalRoundTrip.extras.points.empty());

    const auto& link = cpage.links.items[0];
    CHECK(near(link.left, 0.1) && near(link.bottom, 0.4));
    CHECK(link.target.external && sameText("https://example.com", link.target.uri));
    CHECK(link.target.viewport.page == 3 && near(link.target.viewport.normalized_x, 0.25));
    CHECK(link.target.viewport.coordinate_mask == 3 && link.target.valid);

    const auto& form = cpage.form_fields.items[0];
    CHECK(sameText("form-handle", form.handle));
    CHECK(form.page == 2 && form.pdf_object_number == 20 && form.field_object_number == 21);
    CHECK(form.type == PAPERBOX_FORM_FIELD_TYPE_COMBO_BOX);
    CHECK(sameText("field-partial", form.partial_name) && sameText("Field UI", form.ui_name));
    CHECK(sameText("form.field", form.fully_qualified_name) && sameText("field-group", form.group_name));
    CHECK(near(form.rectangle.left, 0.1) && near(form.rectangle.bottom, 0.4));
    CHECK(form.read_only && form.visible && form.printable);
    CHECK(sameText("field text", form.text) && form.maximum_length == 64);
    CHECK(form.multiline && form.password && sameText("format hint", form.format_hint));
    CHECK(form.checked && sameText("On", form.on_state) && form.no_toggle_to_off && form.radios_in_unison);
    CHECK(sameText("Go", form.button_caption)
          && form.push_button_action == PAPERBOX_FORM_PUSH_BUTTON_ACTION_JAVASCRIPT);
    CHECK(form.choices.length == 2U && sameText("two", form.choices.items[1]));
    CHECK(form.export_values.length == 2U && sameText("2", form.export_values.items[1]));
    CHECK(form.current_choices.length == 1U && form.current_choices.items[0] == 1);
    CHECK(form.editable_combo && form.multi_select);
    const auto& minimalForm = cpage.form_fields.items[1];
    CHECK(minimalForm.choices.items == nullptr && minimalForm.export_values.items == nullptr);
    CHECK(minimalForm.current_choices.items == nullptr && minimalForm.handle.data == nullptr);

    const auto& signature = cpage.signature_fields.items[0];
    CHECK(signature.page == 1 && signature.object_number == 18);
    CHECK(sameText("signature-partial", signature.partial_name));
    CHECK(sameText("form.signature", signature.fully_qualified_name));
    CHECK(signature.read_only && signature.visible);
    CHECK(sameText("Alice Signer", signature.signer_name) && sameText("CN=Alice", signature.signer_subject_dn));
    CHECK(sameText("Approved", signature.reason) && sameText("Winnipeg", signature.location));
    CHECK(signature.signing_time.valid && signature.signing_time.unix_milliseconds == 3000);
    CHECK(sameText("adbe.pkcs7.detached", signature.sub_filter));
    CHECK(near(signature.left, 0.2) && near(signature.bottom, 0.5));
    CHECK(signature.signature_status == PAPERBOX_SIGNATURE_STATUS_VALID);
    CHECK(signature.certificate_status == PAPERBOX_CERTIFICATE_STATUS_TRUSTED);
    CHECK(signature.certificate_status_at_signing_time == PAPERBOX_CERTIFICATE_STATUS_TRUSTED);
    CHECK(signature.certificate_status_current == PAPERBOX_CERTIFICATE_STATUS_UNTRUSTED_ISSUER);
    CHECK(signature.certificate_validation_time.valid
          && signature.certificate_validation_time.unix_milliseconds == 4000);
    CHECK(signature.has_trusted_timestamp && signature.hash_algorithm == PAPERBOX_HASH_ALGORITHM_SHA256);
    CHECK(!signature.certificate.null && signature.certificate.version == 3);
    CHECK(sameBytes({ 1, 2 }, signature.certificate.serial_number));
    CHECK(sameText("issuer-cn", signature.certificate.issuer_common_name));
    CHECK(sameText("issuer-dn", signature.certificate.issuer_distinguished_name));
    CHECK(sameText("issuer@example.com", signature.certificate.issuer_email));
    CHECK(sameText("issuer-org", signature.certificate.issuer_organization));
    CHECK(sameText("subject-cn", signature.certificate.subject_common_name));
    CHECK(sameText("subject-dn", signature.certificate.subject_distinguished_name));
    CHECK(sameText("subject@example.com", signature.certificate.subject_email));
    CHECK(sameText("subject-org", signature.certificate.subject_organization));
    CHECK(sameText("certificate-nickname", signature.certificate.nickname));
    CHECK(signature.certificate.validity_start.valid && signature.certificate.validity_end.unix_milliseconds == 2000);
    CHECK(signature.certificate.key_usage == 0x80U);
    CHECK(sameBytes({ 3, 4 }, signature.certificate.public_key));
    CHECK(signature.certificate.public_key_type == PAPERBOX_PUBLIC_KEY_ALGORITHM_RSA
          && signature.certificate.public_key_strength == 2048);
    CHECK(signature.certificate.self_signed && sameBytes({ 5, 6 }, signature.certificate.der));
    CHECK(signature.byte_range.length == 4U && signature.byte_range.items[3] == 50);
    CHECK(sameBytes({ 7, 8 }, signature.cms_signature));
    CHECK(signature.signs_total_document && signature.signed_field);
    const auto& minimalSignature = cpage.signature_fields.items[1];
    CHECK(minimalSignature.byte_range.items == nullptr && minimalSignature.partial_name.data == nullptr);

    const auto& emptyPage = converted.value.pages.items[1];
    CHECK(emptyPage.number == 0);
    CHECK(emptyPage.geometry.label.data == nullptr);
    CHECK(emptyPage.annotations.items == nullptr && emptyPage.signature_fields.items == nullptr);
    CHECK(emptyPage.links.items == nullptr && emptyPage.form_fields.items == nullptr);

    paperbox::capi::clear(&converted.value);
    CHECK(converted.value.pages.items == nullptr && converted.value.pages.length == 0U);
    CHECK(converted.value.document_epoch == 0);
    paperbox::capi::clear(&converted.value);

    Owned<paperbox_opened_document> emptyDocument;
    paperbox::capi::toC(OpenedDocument { }, emptyDocument.value);
    CHECK(emptyDocument.value.pages.items == nullptr && emptyDocument.value.pages.length == 0U);
    CHECK(emptyDocument.value.document_epoch == 0);

    return 0;
}

int verifyContainerConversions()
{
    OcrResult ocr;
    ocr.status = OcrStatus::Success;
    ocr.boxes = { TextBox { "first", 1, 2, 3, 4, false }, TextBox { "second", 5, 6, 7, 8, true } };
    Owned<paperbox_ocr_result> cOcr;
    paperbox::capi::toC(ocr, cOcr.value);
    CHECK(cOcr.value.status == PAPERBOX_OCR_STATUS_SUCCESS);
    CHECK(cOcr.value.boxes.length == 2U);
    CHECK(sameText("first", cOcr.value.boxes.items[0].text) && near(cOcr.value.boxes.items[0].right, 3));
    CHECK(sameText("second", cOcr.value.boxes.items[1].text) && cOcr.value.boxes.items[1].end_of_line);
    const auto boxesRoundTrip = paperbox::capi::fromCTextBoxes(cOcr.value.boxes.items, cOcr.value.boxes.length);
    CHECK(boxesRoundTrip.size() == 2U && boxesRoundTrip[1].text == "second" && boxesRoundTrip[1].endOfLine);
    paperbox::capi::clear(&cOcr.value);
    CHECK(cOcr.value.boxes.items == nullptr && cOcr.value.status == PAPERBOX_OCR_STATUS_SUCCESS);
    paperbox::capi::clear(&cOcr.value);
    Owned<paperbox_ocr_result> emptyOcr;
    paperbox::capi::toC(OcrResult { }, emptyOcr.value);
    CHECK(emptyOcr.value.boxes.items == nullptr && emptyOcr.value.boxes.length == 0U);

    const std::vector<Font> fonts { Font {
        "FontName", "font-file.ttf", FontType::TrueType, FontEmbedType::FullyEmbedded } };
    Owned<paperbox_font_list> cFonts;
    paperbox::capi::toC(fonts, cFonts.value);
    CHECK(cFonts.value.length == 1U);
    CHECK(sameText("FontName", cFonts.value.items[0].name));
    CHECK(sameText("font-file.ttf", cFonts.value.items[0].file));
    CHECK(cFonts.value.items[0].type == PAPERBOX_FONT_TYPE_TRUE_TYPE);
    CHECK(cFonts.value.items[0].embed_type == PAPERBOX_FONT_EMBED_TYPE_FULLY_EMBEDDED);
    Owned<paperbox_font_list> emptyFonts;
    paperbox::capi::toC(std::vector<Font> { }, emptyFonts.value);
    CHECK(emptyFonts.value.items == nullptr && emptyFonts.value.length == 0U);

    const std::vector<EmbeddedFile> files {
        EmbeddedFile { "file.bin", "attachment", 3, { true, 11 }, { false, 0 }, { 4, 5, 6 }, true },
    };
    Owned<paperbox_embedded_file_list> cFiles;
    paperbox::capi::toC(files, cFiles.value);
    CHECK(cFiles.value.length == 1U);
    CHECK(sameText("file.bin", cFiles.value.items[0].name));
    CHECK(sameText("attachment", cFiles.value.items[0].description));
    CHECK(cFiles.value.items[0].size == 3 && cFiles.value.items[0].creation_date.unix_milliseconds == 11);
    CHECK(!cFiles.value.items[0].modification_date.valid && sameBytes({ 4, 5, 6 }, cFiles.value.items[0].data));
    CHECK(cFiles.value.items[0].content_too_large);
    Owned<paperbox_embedded_file_list> emptyFiles;
    paperbox::capi::toC(std::vector<EmbeddedFile> { }, emptyFiles.value);
    CHECK(emptyFiles.value.items == nullptr);

    DocumentMetadata metadata;
    metadata.values = { { "author", "Alice" }, { "title", "Example" } };
    metadata.pageCount = 3;
    metadata.mimeType = "application/pdf";
    metadata.capabilities = { true, true, true, true };
    Owned<paperbox_document_metadata> cMetadata;
    paperbox::capi::toC(metadata, cMetadata.value);
    CHECK(cMetadata.value.page_count == 3 && sameText("application/pdf", cMetadata.value.mime_type));
    CHECK(cMetadata.value.values.length == 2U);
    const auto* author = findMetadataEntry(cMetadata.value.values, "author");
    CHECK(author != nullptr && sameText("Alice", author->value));
    CHECK(cMetadata.value.capabilities.save_changes && cMetadata.value.capabilities.edit_annotations);
    CHECK(cMetadata.value.capabilities.sign && cMetadata.value.capabilities.layers);
    Owned<paperbox_document_metadata> emptyMetadata;
    paperbox::capi::toC(DocumentMetadata { }, emptyMetadata.value);
    CHECK(emptyMetadata.value.values.items == nullptr && emptyMetadata.value.values.length == 0U);
    CHECK(emptyMetadata.value.capabilities.save_changes == false);

    OutlineNode root;
    root.title = "Root";
    root.open = true;
    root.link.external = true;
    root.link.uri = "https://root.example";
    root.link.viewport.page = 2;
    root.link.viewport.normalizedX = 0.4;
    root.link.viewport.normalizedY = 0.6;
    root.link.viewport.coordinateMask = 3;
    root.link.valid = true;
    root.children = { OutlineNode { "Child", false, ResolvedLink { }, { } } };
    Owned<paperbox_outline_node_list> cOutline;
    paperbox::capi::toC(std::vector<OutlineNode> { root }, cOutline.value);
    CHECK(cOutline.value.length == 1U);
    CHECK(sameText("Root", cOutline.value.items[0].title) && cOutline.value.items[0].open);
    CHECK(sameText("https://root.example", cOutline.value.items[0].link.uri));
    CHECK(cOutline.value.items[0].children.length == 1U);
    CHECK(sameText("Child", cOutline.value.items[0].children.items[0].title));
    CHECK(!cOutline.value.items[0].children.items[0].link.valid);
    Owned<paperbox_outline_node_list> emptyOutline;
    paperbox::capi::toC(std::vector<OutlineNode> { }, emptyOutline.value);
    CHECK(emptyOutline.value.items == nullptr);

    const LayersResponse layers { 77, { LayerEntry { 12, 2, "Layer", LayerType::RadioButton, true, true } } };
    Owned<paperbox_layers_response> cLayers;
    paperbox::capi::toC(layers, cLayers.value);
    CHECK(cLayers.value.generation == 77 && cLayers.value.entries.length == 1U);
    CHECK(cLayers.value.entries.items[0].id == 12 && cLayers.value.entries.items[0].depth == 2);
    CHECK(sameText("Layer", cLayers.value.entries.items[0].name));
    CHECK(cLayers.value.entries.items[0].type == PAPERBOX_LAYER_TYPE_RADIO_BUTTON);
    CHECK(cLayers.value.entries.items[0].selected && cLayers.value.entries.items[0].locked);
    const auto layersRoundTrip = paperbox::capi::fromC(cLayers.value);
    CHECK(layersRoundTrip.generation == 77 && layersRoundTrip.entries.size() == 1U);
    CHECK(layersRoundTrip.entries[0].name == "Layer" && layersRoundTrip.entries[0].type == LayerType::RadioButton);
    CHECK(layersRoundTrip.entries[0].selected && layersRoundTrip.entries[0].locked);
    Owned<paperbox_layers_response> emptyLayers;
    paperbox::capi::toC(LayersResponse { 78, { } }, emptyLayers.value);
    CHECK(emptyLayers.value.entries.items == nullptr && emptyLayers.value.generation == 78);
    CHECK(paperbox::capi::fromC(emptyLayers.value).entries.empty());

    const ExportProfile profile {
        ExportProfileId::Print,
        ExportRepresentation::Vector,
        ExportContent::OriginalSource,
        static_cast<std::uint32_t>(ExportFlag::PageSelection)
            | static_cast<std::uint32_t>(ExportFlag::IncludeAnnotations),
        true,
        false,
        true,
        ExportCancellation::DrainAndDiscard,
    };
    const auto cProfile = paperbox::capi::toC(profile);
    CHECK(cProfile.id == PAPERBOX_EXPORT_PROFILE_ID_PRINT);
    CHECK(cProfile.representation == PAPERBOX_EXPORT_REPRESENTATION_VECTOR);
    CHECK(cProfile.content == PAPERBOX_EXPORT_CONTENT_ORIGINAL_SOURCE);
    CHECK(cProfile.supported_flags == 3U && cProfile.includes_unsaved_changes);
    CHECK(!cProfile.synchronous && cProfile.asynchronous);
    CHECK(cProfile.cancellation == PAPERBOX_EXPORT_CANCELLATION_DRAIN_AND_DISCARD);

    const std::vector<OutputFormatInfo> formats {
        OutputFormatInfo { "pdf", "application/pdf", { "pdf", "PDF" }, { profile } },
        OutputFormatInfo { "txt", "text/plain", { }, { } },
    };
    Owned<paperbox_output_format_list> cFormats;
    paperbox::capi::toC(formats, cFormats.value);
    CHECK(cFormats.value.length == 2U);
    CHECK(sameText("pdf", cFormats.value.items[0].id));
    CHECK(sameText("application/pdf", cFormats.value.items[0].mime_type));
    CHECK(cFormats.value.items[0].extensions.length == 2U);
    CHECK(cFormats.value.items[0].profiles.length == 1U);
    CHECK(cFormats.value.items[1].extensions.items == nullptr && cFormats.value.items[1].profiles.items == nullptr);
    const auto formatsRoundTrip = paperbox::capi::fromC(cFormats.value);
    CHECK(formatsRoundTrip.size() == 2U);
    CHECK(formatsRoundTrip[0].id == "pdf" && formatsRoundTrip[0].extensions.size() == 2U);
    CHECK(formatsRoundTrip[0].profiles.size() == 1U && formatsRoundTrip[0].profiles[0].asynchronous);
    CHECK(formatsRoundTrip[1].extensions.empty() && formatsRoundTrip[1].profiles.empty());
    Owned<paperbox_output_format_list> emptyFormats;
    paperbox::capi::toC(std::vector<OutputFormatInfo> { }, emptyFormats.value);
    CHECK(emptyFormats.value.items == nullptr);

    const SandboxStatus sandbox {
        "Linux",
        "hardened",
        { ProtectionStatus {
              "linux.seccomp", ProtectionCategory::Syscall, ProtectionState::Enforced, true, "1.0", "seccomp active" },
          ProtectionStatus { } },
        { "warning one", "warning two" },
    };
    Owned<paperbox_sandbox_status> cSandbox;
    paperbox::capi::toC(sandbox, cSandbox.value);
    CHECK(sameText("Linux", cSandbox.value.platform) && sameText("hardened", cSandbox.value.profile));
    CHECK(cSandbox.value.protections.length == 2U);
    CHECK(sameText("linux.seccomp", cSandbox.value.protections.items[0].id));
    CHECK(cSandbox.value.protections.items[0].category == PAPERBOX_PROTECTION_CATEGORY_SYSCALL);
    CHECK(cSandbox.value.protections.items[0].state == PAPERBOX_PROTECTION_STATE_ENFORCED);
    CHECK(cSandbox.value.protections.items[0].required && sameText("1.0", cSandbox.value.protections.items[0].version));
    CHECK(sameText("seccomp active", cSandbox.value.protections.items[0].diagnostic));
    CHECK(cSandbox.value.diagnostics.length == 2U && sameText("warning two", cSandbox.value.diagnostics.items[1]));
    const auto sandboxRoundTrip = paperbox::capi::fromC(cSandbox.value);
    CHECK(sandboxRoundTrip.platform == "Linux" && sandboxRoundTrip.protections.size() == 2U);
    CHECK(sandboxRoundTrip.protections[0].id == "linux.seccomp");
    CHECK(sandboxRoundTrip.protections[0].category == ProtectionCategory::Syscall);
    CHECK(sandboxRoundTrip.protections[0].state == ProtectionState::Enforced);
    CHECK(sandboxRoundTrip.protections[0].required && sandboxRoundTrip.protections[0].version == "1.0");
    CHECK(sandboxRoundTrip.diagnostics == std::vector<std::string>({ "warning one", "warning two" }));
    Owned<paperbox_sandbox_status> emptySandbox;
    paperbox::capi::toC(SandboxStatus { }, emptySandbox.value);
    CHECK(emptySandbox.value.protections.items == nullptr && emptySandbox.value.diagnostics.items == nullptr);
    CHECK(paperbox::capi::fromC(emptySandbox.value).protections.empty());

    Owned<paperbox_sign_response> cSignResponse;
    paperbox::capi::toC(SignResponse { SigningResult::BadPassphrase, "bad password" }, cSignResponse.value);
    CHECK(cSignResponse.value.result == PAPERBOX_SIGNING_RESULT_BAD_PASSPHRASE);
    CHECK(sameText("bad password", cSignResponse.value.details));

    FormUpdateResponse formResponse;
    formResponse.affectedFields.reserve(4);
    formResponse.affectedFields.emplace_back("text-field", FormTextValue { "updated" });
    formResponse.affectedFields.emplace_back("check-field", FormCheckValue { true });
    formResponse.affectedFields.emplace_back("choice-field", FormChoiceSelection { { 1, 3 } });
    formResponse.affectedFields.emplace_back("custom-field", FormChoiceCustomText { "custom" });
    formResponse.affectedPages = { 0, 2 };
    Owned<paperbox_form_update_response> cFormResponse;
    paperbox::capi::toC(formResponse, cFormResponse.value);
    CHECK(cFormResponse.value.affected_fields.length == 4U);
    CHECK(sameText("text-field", cFormResponse.value.affected_fields.items[0].handle));
    CHECK(cFormResponse.value.affected_fields.items[0].value.kind == PAPERBOX_FORM_VALUE_KIND_TEXT);
    CHECK(sameText("updated", cFormResponse.value.affected_fields.items[0].value.data.text.text));
    CHECK(cFormResponse.value.affected_fields.items[1].value.kind == PAPERBOX_FORM_VALUE_KIND_CHECK);
    CHECK(cFormResponse.value.affected_fields.items[1].value.data.check.checked);
    CHECK(cFormResponse.value.affected_fields.items[2].value.kind == PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION);
    CHECK(cFormResponse.value.affected_fields.items[2].value.data.choice_selection.selected_indices.length == 2U);
    CHECK(cFormResponse.value.affected_fields.items[2].value.data.choice_selection.selected_indices.items[1] == 3);
    CHECK(cFormResponse.value.affected_fields.items[3].value.kind == PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT);
    CHECK(sameText("custom", cFormResponse.value.affected_fields.items[3].value.data.choice_custom_text.text));
    CHECK(cFormResponse.value.affected_pages.length == 2U && cFormResponse.value.affected_pages.items[1] == 2);
    Owned<paperbox_form_update_response> emptyFormResponse;
    paperbox::capi::toC(FormUpdateResponse { }, emptyFormResponse.value);
    CHECK(emptyFormResponse.value.affected_fields.items == nullptr
          && emptyFormResponse.value.affected_pages.items == nullptr);

    std::deque<Event> events;
    events.emplace_back(signal::OperationFailedEvent { "operation failed", ErrorCode::PermissionDenied });
    events.emplace_back(signal::WorkerDiedEvent { 9 });
    events.emplace_back(signal::WorkerRestartedEvent { });
    events.emplace_back(signal::WorkerUnavailableEvent { });
    events.emplace_back(signal::OcrDoneEvent { 77, 3 });
    events.emplace_back(signal::PageLinksReadyEvent {
        42,
        { PageLinks { 0, { makeRichLink() } }, PageLinks { 1, { } } },
        true,
        "link error",
    });
    events.emplace_back(signal::ExportProgressEvent { 88, 2, 5, ExportPhase::Finalizing, "export error" });
    Owned<paperbox_event_list> cEvents;
    paperbox::capi::toC(events, cEvents.value);
    CHECK(cEvents.value.length == 7U);
    CHECK(cEvents.value.items[0].kind == PAPERBOX_EVENT_KIND_OPERATION_FAILED);
    CHECK(sameText("operation failed", cEvents.value.items[0].data.operation_failed.message));
    CHECK(cEvents.value.items[0].data.operation_failed.code == PAPERBOX_STATUS_PERMISSION_DENIED);
    CHECK(cEvents.value.items[1].kind == PAPERBOX_EVENT_KIND_WORKER_DIED);
    CHECK(cEvents.value.items[1].data.worker_died.exit_code == 9);
    CHECK(cEvents.value.items[2].kind == PAPERBOX_EVENT_KIND_WORKER_RESTARTED);
    CHECK(cEvents.value.items[3].kind == PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE);
    CHECK(cEvents.value.items[4].kind == PAPERBOX_EVENT_KIND_OCR_DONE);
    CHECK(cEvents.value.items[4].data.ocr_done.job_id == 77 && cEvents.value.items[4].data.ocr_done.page == 3);
    CHECK(cEvents.value.items[5].kind == PAPERBOX_EVENT_KIND_PAGE_LINKS_READY);
    CHECK(cEvents.value.items[5].data.page_links_ready.epoch == 42);
    CHECK(cEvents.value.items[5].data.page_links_ready.pages.length == 2U);
    CHECK(sameText("https://example.com",
                   cEvents.value.items[5].data.page_links_ready.pages.items[0].links.items[0].target.uri));
    CHECK(cEvents.value.items[5].data.page_links_ready.resource_limited);
    CHECK(sameText("link error", cEvents.value.items[5].data.page_links_ready.error));
    CHECK(cEvents.value.items[6].kind == PAPERBOX_EVENT_KIND_EXPORT_PROGRESS);
    CHECK(cEvents.value.items[6].data.export_progress.job_id == 88);
    CHECK(cEvents.value.items[6].data.export_progress.completed == 2
          && cEvents.value.items[6].data.export_progress.total == 5);
    CHECK(cEvents.value.items[6].data.export_progress.phase == PAPERBOX_EXPORT_PHASE_FINALIZING);
    CHECK(sameText("export error", cEvents.value.items[6].data.export_progress.error));
    paperbox::capi::clear(&cEvents.value);
    CHECK(cEvents.value.items == nullptr && cEvents.value.length == 0U);
    paperbox::capi::toC(std::deque<Event> { }, cEvents.value);
    CHECK(cEvents.value.items == nullptr && cEvents.value.length == 0U);

    RenderedPage rendered;
    rendered.links.generation = 99;
    rendered.links.links = { makeRichLink() };
    rendered.links.error = "render link warning";
    rendered.documentEpoch = 1234;
    Owned<paperbox_rendered_page> cRendered;
    paperbox::capi::toC(std::move(rendered), cRendered.value);
    CHECK(cRendered.value.frame != nullptr);
    CHECK(cRendered.value.links.generation == 99 && cRendered.value.links.links.length == 1U);
    CHECK(sameText("https://example.com", cRendered.value.links.links.items[0].target.uri));
    CHECK(sameText("render link warning", cRendered.value.links.error));
    CHECK(cRendered.value.document_epoch == 1234);
    paperbox::capi::clear(&cRendered.value);
    CHECK(cRendered.value.frame == nullptr && cRendered.value.links.links.items == nullptr);
    CHECK(cRendered.value.links.error.data == nullptr && cRendered.value.document_epoch == 0);
    paperbox::capi::clear(&cRendered.value);

    return 0;
}

int verifyFromCConversions()
{
    Owned<paperbox_launch_options> cLaunch;
    cLaunch.value.binary = paperbox::capi::toCString("/opt/bin/worker");
    cLaunch.value.tess_data_directories = ownedStrings({ "/usr/share/tessdata", "/opt/tessdata" });
    cLaunch.value.cache_root = paperbox::capi::toCString("/tmp/cache");
    cLaunch.value.bubblewrap = paperbox::capi::toCString("/usr/bin/bwrap");
    const auto launch = paperbox::capi::fromC(cLaunch.value);
    CHECK(launch.binary == "/opt/bin/worker");
    CHECK(launch.tessDataDirectories == std::vector<std::filesystem::path>({ "/usr/share/tessdata", "/opt/tessdata" }));
    CHECK(launch.cacheRoot == "/tmp/cache" && launch.bubblewrap == "/usr/bin/bwrap");
    const auto emptyLaunch = paperbox::capi::fromC(paperbox_launch_options { });
    CHECK(emptyLaunch.binary.empty() && emptyLaunch.tessDataDirectories.empty());

    Owned<paperbox_open_options> cOpen;
    cOpen.value.type = PAPERBOX_DOCUMENT_TYPE_EPUB;
    cOpen.value.password = paperbox::capi::toCString("secret");
    const auto open = paperbox::capi::fromC(cOpen.value);
    CHECK(open.type == DocumentType::Epub && open.password == "secret");

    paperbox_page_render_request cRender { };
    cRender.page = 4;
    cRender.width = 800;
    cRender.height = 600;
    cRender.has_tile = true;
    cRender.tile = { 10, 20, 300, 400 };
    cRender.include_links = true;
    cRender.has_document_epoch = true;
    cRender.document_epoch = 55;
    const auto render = paperbox::capi::fromC(cRender);
    CHECK(render.page == 4 && render.width == 800 && render.height == 600);
    CHECK(render.tile.has_value() && render.tile->x == 10 && render.tile->height == 400);
    CHECK(render.includeLinks && render.documentEpoch == std::optional<std::uint64_t>(55));
    const auto defaultRender = paperbox::capi::fromC(paperbox_page_render_request { });
    CHECK(defaultRender.page == 0 && defaultRender.width == 0 && defaultRender.height == 0);
    CHECK(!defaultRender.tile.has_value() && !defaultRender.includeLinks && !defaultRender.documentEpoch.has_value());

    Owned<paperbox_document_settings> cSettings;
    cSettings.value.graphics_antialiasing = 3;
    cSettings.value.text_antialiasing = 4;
    cSettings.value.image_quality = 5;
    cSettings.value.interpolate_images = false;
    cSettings.value.memory_cache_bytes = 123456;
    cSettings.value.idle_trim_aggressiveness = 3;
    cSettings.value.paper_color_rgb = 0x112233;
    cSettings.value.epub.font_size = 17;
    cSettings.value.epub.line_spacing = PAPERBOX_EPUB_LINE_SPACING_SPARSE;
    cSettings.value.epub.page_size = PAPERBOX_EPUB_PAGE_SIZE_A3;
    cSettings.value.epub.font_family = PAPERBOX_EPUB_FONT_FAMILY_MONOSPACE;
    cSettings.value.epub.ignore_builtin_css = true;
    cSettings.value.epub.custom_css_base64 = paperbox::capi::toCString("Y3Nz");
    cSettings.value.form_javascript_enabled = true;
    cSettings.value.overprint_simulation = true;
    cSettings.value.document_theme = PAPERBOX_DOCUMENT_THEME_DARK;
    const auto settings = paperbox::capi::fromC(cSettings.value);
    CHECK(settings.graphicsAntialiasing == 3 && settings.textAntialiasing == 4 && settings.imageQuality == 5);
    CHECK(!settings.interpolateImages && settings.memoryCacheBytes == 123456);
    CHECK(settings.idleTrimAggressiveness == 3 && settings.paperColorRgb == 0x112233U);
    CHECK(settings.epub.fontSize == 17 && settings.epub.lineSpacing == EpubLineSpacing::Sparse);
    CHECK(settings.epub.pageSize == EpubPageSize::A3 && settings.epub.fontFamily == EpubFontFamily::Monospace);
    CHECK(settings.epub.ignoreBuiltinCss && settings.epub.customCssBase64 == "Y3Nz");
    CHECK(settings.formJavaScriptEnabled && settings.overprintSimulation
          && settings.documentTheme == DocumentTheme::Dark);
    paperbox::capi::clear(&cSettings.value.epub);
    CHECK(cSettings.value.epub.custom_css_base64.data == nullptr);

    Owned<paperbox_export_options> cExport;
    cExport.value.format_id = paperbox::capi::toCString("pdf");
    cExport.value.profile_id = PAPERBOX_EXPORT_PROFILE_ID_SOURCE_WITH_REFERENCES;
    cExport.value.pages = ownedInts({ 2, 0 });
    cExport.value.flags = 8;
    const auto exportOptions = paperbox::capi::fromC(cExport.value);
    CHECK(exportOptions.formatId == "pdf" && exportOptions.profileId == ExportProfileId::SourceWithReferences);
    CHECK(exportOptions.pages == std::vector<std::int32_t>({ 2, 0 }) && exportOptions.flags == 8);
    const auto emptyExport = paperbox::capi::fromC(paperbox_export_options { });
    CHECK(emptyExport.formatId.empty() && emptyExport.pages.empty());
    paperbox_export_options badPages { };
    badPages.pages = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badPages); }, "integer list pointer is null"));

    const auto layer = paperbox::capi::fromC(paperbox_set_layer_request { 12, 4, true });
    CHECK(layer.generation == 12 && layer.id == 4 && layer.selected);

    Owned<paperbox_sign_options> cSign;
    cSign.value.page = 3;
    cSign.value.rectangle = { 0.1, 0.2, 0.3, 0.4 };
    cSign.value.certificate_nickname = paperbox::capi::toCString("nickname");
    cSign.value.certificate_subject_common_name = paperbox::capi::toCString("Subject CN");
    cSign.value.existing_field_object_number = 44;
    cSign.value.appearance.elements = 0x7F;
    cSign.value.appearance.reason = paperbox::capi::toCString("reason");
    cSign.value.appearance.location = paperbox::capi::toCString("location");
    cSign.value.appearance.signing_epoch_seconds = 9000;
    cSign.value.appearance.signing_display_date = paperbox::capi::toCString("Jan 1, 2026");
    cSign.value.appearance.background_image = paperbox::capi::toCBytes(std::array<std::uint8_t, 2> { 1, 2 });
    cSign.value.appearance.draw_border = true;
    cSign.value.appearance.emblem_image = paperbox::capi::toCBytes(std::array<std::uint8_t, 2> { 3, 4 });
    const auto sign = paperbox::capi::fromC(cSign.value);
    CHECK(sign.page == 3 && near(sign.rectangle.left, 0.1) && near(sign.rectangle.bottom, 0.4));
    CHECK(sign.certificateNickname == "nickname" && sign.certificateSubjectCommonName == "Subject CN");
    CHECK(sign.existingFieldObjectNumber == 44);
    CHECK(sign.appearance.elements == 0x7F && sign.appearance.reason == "reason");
    CHECK(sign.appearance.location == "location" && sign.appearance.signingEpochSeconds == 9000);
    CHECK(sign.appearance.signingDisplayDate == "Jan 1, 2026" && sign.appearance.drawBorder);
    CHECK(sign.appearance.backgroundImage == std::vector<std::uint8_t>({ 1, 2 }));
    CHECK(sign.appearance.emblemImage == std::vector<std::uint8_t>({ 3, 4 }));
    paperbox::capi::clear(&cSign.value.appearance);
    CHECK(cSign.value.appearance.reason.data == nullptr && cSign.value.appearance.location.data == nullptr);

    {
        Owned<paperbox_form_update_request> request;
        request.value.handle = paperbox::capi::toCString("text-handle");
        request.value.value.kind = PAPERBOX_FORM_VALUE_KIND_TEXT;
        request.value.value.data.text.text = paperbox::capi::toCString("new text");
        const auto update = paperbox::capi::fromC(request.value);
        CHECK(update.handle == "text-handle" && std::get<FormTextValue>(update.value).text == "new text");
    }
    {
        Owned<paperbox_form_update_request> request;
        request.value.handle = paperbox::capi::toCString("check-handle");
        request.value.value.kind = PAPERBOX_FORM_VALUE_KIND_CHECK;
        request.value.value.data.check.checked = true;
        const auto update = paperbox::capi::fromC(request.value);
        CHECK(std::get<FormCheckValue>(update.value).checked);
    }
    {
        Owned<paperbox_form_update_request> request;
        request.value.handle = paperbox::capi::toCString("selection-handle");
        request.value.value.kind = PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION;
        request.value.value.data.choice_selection.selected_indices = ownedInts({ 2, 4 });
        const auto update = paperbox::capi::fromC(request.value);
        CHECK(std::get<FormChoiceSelection>(update.value).selectedIndices == std::vector<int>({ 2, 4 }));
    }
    {
        Owned<paperbox_form_update_request> request;
        request.value.handle = paperbox::capi::toCString("custom-handle");
        request.value.value.kind = PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT;
        request.value.value.data.choice_custom_text.text = paperbox::capi::toCString("custom text");
        const auto update = paperbox::capi::fromC(request.value);
        CHECK(std::get<FormChoiceCustomText>(update.value).text == "custom text");
    }
    {
        Owned<paperbox_form_update_request> invalid;
        invalid.value.value.kind = static_cast<paperbox_form_value_kind>(99);
        CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(invalid.value); }, "invalid form value kind"));
        invalid.value.value.kind = PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION;
        invalid.value.value.data.choice_selection.selected_indices = { nullptr, 1U };
        CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(invalid.value); }, "integer list pointer is null"));
    }

    Owned<paperbox_form_reset_request> cReset;
    cReset.value.handle = paperbox::capi::toCString("reset-handle");
    CHECK(paperbox::capi::fromC(cReset.value).handle == "reset-handle");
    Owned<paperbox_form_button_click_request> cClick;
    cClick.value.handle = paperbox::capi::toCString("click-handle");
    CHECK(paperbox::capi::fromC(cClick.value).handle == "click-handle");

    const std::array<paperbox_string, 2> strings { paperbox_string { "one", 3 }, paperbox_string { "two", 3 } };
    CHECK(paperbox::capi::fromCStrings(strings.data(), strings.size()) == std::vector<std::string>({ "one", "two" }));
    CHECK(paperbox::capi::fromCStrings(nullptr, 0).empty());
    CHECK(throwsInvalidInput([] { (void)paperbox::capi::fromCStrings(nullptr, 1); }, "list pointer is null"));

    const paperbox_text_box box { paperbox_string { "box", 3 }, 0.1, 0.2, 0.3, 0.4, true };
    const auto boxes = paperbox::capi::fromCTextBoxes(&box, 1);
    CHECK(boxes.size() == 1U && boxes[0].text == "box" && boxes[0].endOfLine);
    CHECK(paperbox::capi::fromCTextBoxes(nullptr, 0).empty());
    CHECK(throwsInvalidInput([] { (void)paperbox::capi::fromCTextBoxes(nullptr, 1); }, "list pointer is null"));

    paperbox_output_format_list badFormats { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badFormats); }, "list pointer is null"));
    paperbox_layers_response badLayers { };
    badLayers.entries = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badLayers); }, "list pointer is null"));
    paperbox_sandbox_status badSandbox { };
    badSandbox.protections = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badSandbox); }, "list pointer is null"));
    badSandbox.protections = { };
    badSandbox.diagnostics = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badSandbox); }, "list pointer is null"));

    Owned<paperbox_annotation> badAnnotation;
    badAnnotation.value.extras.extension = { nullptr, 1U };
    CHECK(
        throwsInvalidInput([&] { (void)paperbox::capi::fromC(badAnnotation.value); }, "value object pointer is null"));
    badAnnotation.value.extras.extension.items = paperbox::capi::allocArray<paperbox_value_object_entry>(1);
    badAnnotation.value.extras.extension.length = 1U;
    badAnnotation.value.extras.extension.items[0].value.kind = static_cast<paperbox_value_kind>(99);
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badAnnotation.value); }, "invalid value kind"));
    badAnnotation.value.extras.extension.items[0].value = { };
    badAnnotation.value.extras.extension.items[0].value.kind = PAPERBOX_VALUE_KIND_ARRAY;
    badAnnotation.value.extras.extension.items[0].value.data.array = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badAnnotation.value); }, "list pointer is null"));
    paperbox::capi::clear(&badAnnotation.value.extras);
    badAnnotation.value.uuid = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badAnnotation.value); }, "string data is null"));
    badAnnotation.value.uuid = { };
    badAnnotation.value.extras.has_stamp_image = true;
    badAnnotation.value.extras.stamp_image = { nullptr, 1U };
    CHECK(throwsInvalidInput([&] { (void)paperbox::capi::fromC(badAnnotation.value); }, "byte buffer data is null"));

    return 0;
}

template <class T> void clearNull()
{
    paperbox::capi::clear(static_cast<T*>(nullptr));
}

int verifyNullClears()
{
    paperbox_annotation_handle handle { };
    paperbox::capi::toC(model::AnnotationHandle { "annotation-handle" }, handle);
    CHECK(sameText("annotation-handle", handle.value));
    paperbox::capi::clear(&handle);
    CHECK(handle.value.data == nullptr && handle.value.length == 0);

    clearNull<paperbox_string>();
    clearNull<paperbox_bytes>();
    clearNull<paperbox_string_list>();
    clearNull<paperbox_i32_list>();
    clearNull<paperbox_i64_list>();
    clearNull<paperbox_error>();
    clearNull<paperbox_text_box>();
    clearNull<paperbox_text_box_list>();
    clearNull<paperbox_ocr_result>();
    clearNull<paperbox_point_list>();
    clearNull<paperbox_point_list_list>();
    clearNull<paperbox_quad_list>();
    clearNull<paperbox_resolved_link>();
    clearNull<paperbox_link>();
    clearNull<paperbox_link_list>();
    clearNull<paperbox_render_links>();
    clearNull<paperbox_rendered_page>();
    clearNull<paperbox_font>();
    clearNull<paperbox_font_list>();
    clearNull<paperbox_embedded_file>();
    clearNull<paperbox_embedded_file_list>();
    clearNull<paperbox_page_geometry>();
    clearNull<paperbox_page_info>();
    clearNull<paperbox_page_info_list>();
    clearNull<paperbox_page_links>();
    clearNull<paperbox_page_links_list>();
    clearNull<paperbox_epub_layout_settings>();
    clearNull<paperbox_document_settings>();
    clearNull<paperbox_metadata_entry>();
    clearNull<paperbox_metadata_entry_list>();
    clearNull<paperbox_document_metadata>();
    clearNull<paperbox_outline_node>();
    clearNull<paperbox_outline_node_list>();
    clearNull<paperbox_certificate>();
    clearNull<paperbox_signature_field>();
    clearNull<paperbox_signature_field_list>();
    clearNull<paperbox_form_field>();
    clearNull<paperbox_form_field_list>();
    clearNull<paperbox_form_text_value>();
    clearNull<paperbox_form_choice_selection>();
    clearNull<paperbox_form_choice_custom_text>();
    clearNull<paperbox_form_value>();
    clearNull<paperbox_form_update_request>();
    clearNull<paperbox_form_reset_request>();
    clearNull<paperbox_form_button_click_request>();
    clearNull<paperbox_form_field_state>();
    clearNull<paperbox_form_field_state_list>();
    clearNull<paperbox_form_update_response>();
    clearNull<paperbox_value>();
    clearNull<paperbox_value_list>();
    clearNull<paperbox_value_object_entry>();
    clearNull<paperbox_value_object_list>();
    clearNull<paperbox_annotation_appearance>();
    clearNull<paperbox_annotation_style>();
    clearNull<paperbox_annotation_extras>();
    clearNull<paperbox_annotation>();
    clearNull<paperbox_annotation_list>();
    clearNull<paperbox_annotation_handle>();
    clearNull<paperbox_layer_entry>();
    clearNull<paperbox_layer_entry_list>();
    clearNull<paperbox_layers_response>();
    clearNull<paperbox_export_profile_list>();
    clearNull<paperbox_output_format_info>();
    clearNull<paperbox_output_format_list>();
    clearNull<paperbox_export_options>();
    clearNull<paperbox_signature_appearance>();
    clearNull<paperbox_sign_options>();
    clearNull<paperbox_sign_response>();
    clearNull<paperbox_protection_status>();
    clearNull<paperbox_protection_status_list>();
    clearNull<paperbox_sandbox_status>();
    clearNull<paperbox_launch_options>();
    clearNull<paperbox_open_options>();
    clearNull<paperbox_opened_document>();
    clearNull<paperbox_event>();
    clearNull<paperbox_event_list>();

    paperbox_string_clear(nullptr);
    paperbox_bytes_clear(nullptr);
    paperbox_error_clear(nullptr);
    paperbox_event_list_clear(nullptr);
    paperbox_opened_document_clear(nullptr);
    paperbox_resolved_link_clear(nullptr);
    paperbox_text_box_list_clear(nullptr);
    paperbox_ocr_result_clear(nullptr);
    paperbox_font_list_clear(nullptr);
    paperbox_embedded_file_list_clear(nullptr);
    paperbox_outline_node_list_clear(nullptr);
    paperbox_layers_response_clear(nullptr);
    paperbox_sandbox_status_clear(nullptr);
    paperbox_document_metadata_clear(nullptr);
    paperbox_annotation_handle_clear(nullptr);
    paperbox_output_format_list_clear(nullptr);
    paperbox_sign_response_clear(nullptr);
    paperbox_form_update_response_clear(nullptr);
    paperbox_rendered_page_clear(nullptr);

    return 0;
}

} // namespace

int main()
{
    if (verifyPrimitiveHelpers() != 0)
        return 1;
    if (verifyCatchingHelpers() != 0)
        return 1;
    if (verifyDefaultsAndCacheHelpers() != 0)
        return 1;
    if (verifyOpenedDocumentConversion() != 0)
        return 1;
    if (verifyContainerConversions() != 0)
        return 1;
    if (verifyFromCConversions() != 0)
        return 1;
    if (verifyNullClears() != 0)
        return 1;
    return 0;
}
