// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/export/formats.hpp"
#include "host/transport/request_timeout.hpp"
#include "internal/model/limits.hpp"
#include "internal/model/sandbox_status.hpp"
#include "internal/model/validation_helpers.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/validation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " #condition "\n";                                                             \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

int main()
{
    using namespace paperbox::model;
    using namespace ::paperbox::internal::protocol;
    using paperbox::worker::engine::outputFormatsFor;

    struct MimeCase {
        DocumentType type;
        const char* input;
        const char* canonical;
    };

    const std::array mimeCases {
        MimeCase { DocumentType::Epub, "application/epub+zip", "application/epub+zip" },
        MimeCase { DocumentType::Mobi, "application/x-mobipocket-ebook", "application/x-mobipocket-ebook" },
        MimeCase { DocumentType::Kindle, "application/vnd.amazon.mobi8-ebook", "application/vnd.amazon.mobi8-ebook" },
        MimeCase { DocumentType::Kindle, "application/x-mobi8-ebook", "application/vnd.amazon.mobi8-ebook" },
        MimeCase { DocumentType::Pdf, "application/pdf", "application/pdf" },
        MimeCase { DocumentType::Pdf, "application/x-pdf", "application/pdf" },
        MimeCase { DocumentType::Xps, "application/vnd.ms-xpsdocument", "application/vnd.ms-xpsdocument" },
        MimeCase { DocumentType::Xps, "application/xps", "application/vnd.ms-xpsdocument" },
        MimeCase { DocumentType::Xps, "application/oxps", "application/vnd.ms-xpsdocument" },
        MimeCase { DocumentType::Unknown, "application/octet-stream", "application/octet-stream" },
        MimeCase { DocumentType::Unknown, "application/PDF", "application/octet-stream" },
        MimeCase { DocumentType::Unknown, "", "application/octet-stream" },
    };
    for (const auto& row : mimeCases) {
        CHECK(documentTypeFromMime(row.input) == row.type);
        CHECK(documentTypeToMime(row.type) == row.canonical);
    }
    CHECK(documentTypeToMime(static_cast<DocumentType>(254)) == "application/octet-stream");

    struct ExportCase {
        DocumentType type;
        const char* format;
        ExportProfileId profile;
        bool async;
        bool supported;
    };

    const std::array cases {
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::Native, false, true },
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::Native, true, false },
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::Flattened, false, true },
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::Print, false, true },
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::WithReferences, false, false },
        ExportCase { DocumentType::Epub, "azw3", ExportProfileId::Converted, false, true },
        ExportCase { DocumentType::Epub, "epub", ExportProfileId::Converted, false, false },
        ExportCase { DocumentType::Kindle, "epub", ExportProfileId::Converted, false, true },
        ExportCase { DocumentType::Kindle, "azw3", ExportProfileId::Converted, false, false },
        ExportCase { DocumentType::Epub, "html", ExportProfileId::Converted, false, true },
        ExportCase { DocumentType::Kindle, "html", ExportProfileId::Converted, false, true },
        ExportCase { DocumentType::Mobi, "html", ExportProfileId::Converted, false, false },
        ExportCase { DocumentType::Mobi, "azw3", ExportProfileId::Converted, false, false },
        ExportCase { DocumentType::Epub, "pdf", ExportProfileId::Print, false, true },
        ExportCase { DocumentType::Mobi, "pdf", ExportProfileId::WithReferences, false, true },
        ExportCase { DocumentType::Kindle, "pdf", ExportProfileId::SourceWithReferences, true, true },
        ExportCase { DocumentType::Epub, "pdf", ExportProfileId::SourceWithReferences, false, false },
        ExportCase { DocumentType::Epub, "pdf", ExportProfileId::WithReferences, true, false },
        ExportCase { DocumentType::Unknown, "pdf", ExportProfileId::Print, false, false },
        ExportCase { DocumentType::Pdf, "unknown", ExportProfileId::Native, false, false },
        ExportCase { DocumentType::Pdf, "pdf", ExportProfileId::Invalid, false, false }
    };
    for (const auto& c : cases) {
        const auto formats = outputFormatsFor(c.type);
        const ExportOptions options { c.format, c.profile, { }, 0 };
        std::string error;
        const auto* profile = findExportProfile(formats, options, c.async, 3, &error);
        CHECK((profile != nullptr) == c.supported);
        CHECK(c.supported || !error.empty());
        if (c.async && profile) {
            CHECK(profile->content == ExportContent::OriginalSource);
            CHECK(!profile->includesUnsavedChanges);
            CHECK(profile->cancellation == ExportCancellation::DrainAndDiscard);
        }
    }
    const auto formats = outputFormatsFor(DocumentType::Pdf);
    ExportOptions options { "pdf", ExportProfileId::Print, { 2, 0 }, 1 };
    CHECK(findExportProfile(formats, options, false, 3));
    options.pages = { 3 };
    CHECK(!findExportProfile(formats, options, false, 3));
    options.pages = { -1 };
    CHECK(!isValidExportOptions(options));
    options.pages = { 0, 0, 0, 0 };
    CHECK(!findExportProfile(formats, options, false, 3));
    options.pages = { 0 };
    options.profileId = ExportProfileId::Native;
    CHECK(!findExportProfile(formats, options, false, 3));
    options.pages.clear();
    options.flags = 1u << 31;
    CHECK(!isValidExportOptions(options));
    options.flags = static_cast<std::uint32_t>(ExportFlag::IncludeReferences);
    CHECK(!findExportProfile(formats, options, false, 3));
    options.flags = 0;
    options.formatId = std::string("pdf\0junk", 8);
    CHECK(!isValidExportOptions(options));
    options.formatId.assign(129, 'x');
    CHECK(!isValidExportOptions(options));
    options.formatId = "pdf";
    for (const auto profile :
         { ExportProfileId::Invalid, static_cast<ExportProfileId>(7), static_cast<ExportProfileId>(255) }) {
        options.profileId = profile;
        CHECK(!isValidExportOptions(options));
    }
    ExportRequest request { { 1 }, { }, { "pdf", ExportProfileId::Print, { }, 0 }, false };
    CHECK(isValidExportRequest(request));
    request.input.transferId = 2;
    CHECK(!isValidExportRequest(request));
    request.asynchronous = true;
    CHECK(isValidExportRequest(request));
    request.input.transferId = 1;
    CHECK(!isValidExportRequest(request));
    request.input.transferId = 0;
    CHECK(!isValidExportRequest(request));
    request.output.transferId = 0;
    CHECK(!isValidExportRequest(request));
    CHECK(::paperbox::host::requestTimeoutFor(
              ExportRequest { { 1 }, { }, { "epub", ExportProfileId::Converted, { }, 0 }, false })
          == paperbox::internal::ipc::timeout::ExportMs);
    request.asynchronous = true;
    CHECK(::paperbox::host::requestTimeoutFor(request) == paperbox::internal::ipc::timeout::GenericOpMs);

    CHECK(!SandboxStatus { }.isFullyHardened());
    CHECK(isolation({ }) == IsolationLevel::Unknown);
    for (const auto* platform : { "linux", "freebsd", "future-os" }) {
        SandboxStatus status {
            platform,
            "platform-profile.v1",
            { { "os.control", ProtectionCategory::Process, ProtectionState::Enforced, true, "1", { } },
              { "os.optional", ProtectionCategory::Memory, ProtectionState::Unavailable, false, { }, { } } },
            { }
        };
        CHECK(status.isFullyHardened());
        status.protections[0].id.clear();
        CHECK(!status.isFullyHardened());
        status.protections[0].id = "os.control";
        CHECK(isolation(status) == IsolationLevel::Full);
        for (const auto state : { ProtectionState::Unknown,
                                  ProtectionState::Unavailable,
                                  ProtectionState::Disabled,
                                  ProtectionState::Failed }) {
            status.protections[0].state = state;
            CHECK(!status.isFullyHardened());
        }
        status.protections[1].state = ProtectionState::Enforced;
        CHECK(!status.isPartiallyActive()); // Optional hardening alone is not isolation.
        status.protections[1].required = true;
        CHECK(status.isPartiallyActive());
        CHECK(isolation(status) == IsolationLevel::Degraded);
        status.profile.clear();
        CHECK(!status.isFullyHardened());
    }
    SandboxStatus optionalOnly {
        "freebsd",
        "profile",
        { { "freebsd.capsicum", ProtectionCategory::Process, ProtectionState::Enforced, false, { }, { } } },
        { }
    };
    CHECK(!optionalOnly.isFullyHardened());
    CHECK(!optionalOnly.isPartiallyActive());
    CHECK(isolation(optionalOnly) == IsolationLevel::None);

    struct ProtectionStateNameCase {
        ProtectionState state;
        std::string_view expected;
    };
    const std::array protectionStateNames {
        ProtectionStateNameCase { ProtectionState::Unknown, "unknown" },
        ProtectionStateNameCase { ProtectionState::Enforced, "enforced" },
        ProtectionStateNameCase { ProtectionState::Unavailable, "unavailable" },
        ProtectionStateNameCase { ProtectionState::Disabled, "disabled" },
        ProtectionStateNameCase { ProtectionState::Failed, "failed" },
        ProtectionStateNameCase { static_cast<ProtectionState>(99), "unknown" },
    };
    for (const auto& row : protectionStateNames)
        CHECK(protectionStateName(row.state) == row.expected);

    struct ProtectionCategoryNameCase {
        ProtectionCategory category;
        std::string_view expected;
    };
    const std::array protectionCategoryNames {
        ProtectionCategoryNameCase { ProtectionCategory::Filesystem, "filesystem" },
        ProtectionCategoryNameCase { ProtectionCategory::Network, "network" },
        ProtectionCategoryNameCase { ProtectionCategory::Syscall, "syscall" },
        ProtectionCategoryNameCase { ProtectionCategory::Process, "process" },
        ProtectionCategoryNameCase { ProtectionCategory::Resources, "resources" },
        ProtectionCategoryNameCase { ProtectionCategory::Memory, "memory" },
        ProtectionCategoryNameCase { ProtectionCategory::Transport, "transport" },
        ProtectionCategoryNameCase { ProtectionCategory::Other, "other" },
        ProtectionCategoryNameCase { static_cast<ProtectionCategory>(99), "other" },
    };
    for (const auto& row : protectionCategoryNames)
        CHECK(protectionCategoryName(row.category) == row.expected);

    struct IsolationLevelNameCase {
        IsolationLevel level;
        std::string_view expected;
    };
    const std::array isolationLevelNames {
        IsolationLevelNameCase { IsolationLevel::Unknown, "unknown" },
        IsolationLevelNameCase { IsolationLevel::Full, "full" },
        IsolationLevelNameCase { IsolationLevel::Degraded, "degraded" },
        IsolationLevelNameCase { IsolationLevel::None, "none" },
        IsolationLevelNameCase { static_cast<IsolationLevel>(99), "unknown" },
    };
    for (const auto& row : isolationLevelNames)
        CHECK(isolationLevelName(row.level) == row.expected);

    const SandboxStatus namedWithoutProtections { "linux", "platform-profile.v1", { }, { } };
    CHECK(isolation(namedWithoutProtections) == IsolationLevel::Unknown);
    const SandboxStatus requiredUnknown {
        "linux",
        "platform-profile.v1",
        { { "os.unknown", ProtectionCategory::Process, ProtectionState::Unknown, true, { }, { } } },
        { }
    };
    CHECK(isolation(requiredUnknown) == IsolationLevel::Unknown);
    const SandboxStatus requiredDisabled {
        "linux",
        "platform-profile.v1",
        { { "os.disabled", ProtectionCategory::Process, ProtectionState::Disabled, true, { }, { } } },
        { }
    };
    CHECK(isolation(requiredDisabled) == IsolationLevel::None);

    const auto rejectsWith = [](const auto& value, auto validator, std::string_view expected) {
        std::string_view reason = "unchanged";
        if (validator(value, &reason) || reason != expected)
            return false;
        reason = "unchanged";
        return !validator(value, nullptr) && reason == "unchanged";
    };
    const auto rejects = [](const auto& value, auto validator) {
        std::string_view reason;
        return !validator(value, &reason) && !reason.empty();
    };

    struct Utf8Case {
        std::string_view bytes;
        bool valid;
    };
    const std::array<Utf8Case, 20> utf8Cases {
        Utf8Case { "ascii", true },
        Utf8Case { "\xC2\x80", true },
        Utf8Case { "\xDF\xBF", true },
        Utf8Case { "\xE0\xA0\x80", true },
        Utf8Case { "\xED\x9F\xBF", true },
        Utf8Case { "\xEE\x80\x80", true },
        Utf8Case { "\xF0\x90\x80\x80", true },
        Utf8Case { "\xF4\x8F\xBF\xBF", true },
        Utf8Case { "\x80", false },
        Utf8Case { "\xC2", false },
        Utf8Case { "\xC0\x80", false },
        Utf8Case { "\xE0\x80\x80", false },
        Utf8Case { "\xE2\x82", false },
        Utf8Case { "\xE2\x28\xA1", false },
        Utf8Case { "\xED\xA0\x80", false },
        Utf8Case { "\xF0\x80\x80\x80", false },
        Utf8Case { "\xF0\x90\x80", false },
        Utf8Case { "\xF0\x90\x28\x80", false },
        Utf8Case { "\xF4\x90\x80\x80", false },
        Utf8Case { "\xF5\x80\x80\x80", false },
    };
    for (const auto& row : utf8Cases)
        CHECK(isValidUtf8(row.bytes) == row.valid);

    CHECK(isValidDocumentSettings({ }));
    const auto rejectsSetting = [&](auto mutate, std::string_view message) {
        DocumentSettings settings;
        mutate(settings);
        return rejectsWith(settings, isValidDocumentSettings, message);
    };
    CHECK(rejectsSetting([](auto& settings) { settings.imageQuality = -1; }, "image quality is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.imageQuality = 3; }, "image quality is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.idleTrimAggressiveness = -1; }, "idle trim level is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.idleTrimAggressiveness = 4; }, "idle trim level is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.epub.lineSpacing = static_cast<EpubLineSpacing>(3); },
                         "EPUB line spacing is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.epub.pageSize = static_cast<EpubPageSize>(5); },
                         "EPUB page size is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.epub.fontFamily = static_cast<EpubFontFamily>(4); },
                         "EPUB font family is invalid"));
    CHECK(rejectsSetting([](auto& settings) { settings.epub.customCssBase64 = "A-B_"; },
                         "EPUB custom CSS encoding is invalid"));

    CHECK(isValidLinks({ }));
    std::array<Link, 1> linkSet { };
    CHECK(isValidLinks(linkSet));
    linkSet.front().left = std::numeric_limits<double>::quiet_NaN();
    CHECK(!isValidLinks(linkSet));
    linkSet.front() = Link { 0, 0, -1, 0, { } };
    CHECK(!isValidLinks(linkSet));
    linkSet.front() = Link { };
    linkSet.front().target.uri.assign(::paperbox::limit::MaxLinkStringBytes + 1, 'x');
    CHECK(!isValidLinks(linkSet));
    linkSet.front().target.uri = std::string("bad\0uri", 7);
    CHECK(!isValidLinks(linkSet));
    const std::vector<Link> excessiveLinks(::paperbox::limit::MaxPageLinks + 1);
    CHECK(!isValidLinks(excessiveLinks));

    Annotation annotation;
    CHECK(isValidAnnotation(annotation));
    annotation.extras.points.resize(::paperbox::limit::MaxAnnotationPoints + 1);
    CHECK(rejectsWith(annotation, isValidAnnotation, "annotation points count exceeds limit"));
    annotation.extras = { };
    annotation.extras.quads.resize(::paperbox::limit::MaxAnnotationQuads + 1);
    CHECK(rejectsWith(annotation, isValidAnnotation, "annotation quads count exceeds limit"));
    annotation.extras = { };
    annotation.extras.inkPaths.resize(::paperbox::limit::MaxAnnotationInkPaths + 1);
    CHECK(rejectsWith(annotation, isValidAnnotation, "annotation ink paths count exceeds limit"));
    annotation.extras = { };
    annotation.extras.inkPaths.resize(9);
    for (auto& path : annotation.extras.inkPaths)
        path.resize(4000);
    CHECK(rejectsWith(annotation, isValidAnnotation, "annotation ink points count exceeds limit"));
    annotation.extras = { };
    annotation.extras.callout.resize(::paperbox::limit::MaxAnnotationCalloutPoints + 1);
    CHECK(rejectsWith(annotation, isValidAnnotation, "annotation callout points count exceeds limit"));

    FormField field;
    field.handle = "field-1";
    field.page = 0;
    field.rectangle = { 0, 0, 1, 1 };
    CHECK(isValidFormField(field));
    auto invalidField = field;
    invalidField.page = -1;
    CHECK(rejectsWith(invalidField, isValidFormField, "form field page index is negative"));
    invalidField = field;
    invalidField.handle.clear();
    CHECK(rejectsWith(invalidField, isValidFormField, "form field handle is empty"));
    invalidField = field;
    invalidField.handle.assign(::paperbox::limit::MaxFormFieldHandleBytes + 1, 'h');
    CHECK(rejectsWith(invalidField, isValidFormField, "form field handle exceeds limit"));
    invalidField = field;
    invalidField.handle = std::string("bad\0handle", 10);
    CHECK(rejectsWith(invalidField, isValidFormField, "form field handle contains invalid UTF-8 or embedded NUL"));
    invalidField = field;
    invalidField.partialName.assign(::paperbox::limit::MaxFormNameBytes + 1, 'n');
    CHECK(rejectsWith(invalidField, isValidFormField, "form field name exceeds limit"));
    invalidField = field;
    invalidField.text.assign(::paperbox::limit::MaxFormFieldStringBytes + 1, 't');
    CHECK(rejectsWith(invalidField, isValidFormField, "form field text exceeds limit"));
    invalidField = field;
    invalidField.choices.resize(::paperbox::limit::MaxFormChoices + 1);
    CHECK(rejectsWith(invalidField, isValidFormField, "form field choices count exceeds limit"));
    invalidField = field;
    invalidField.choices = { "One" };
    invalidField.exportValues = { "1", "2" };
    CHECK(rejectsWith(invalidField, isValidFormField, "form field export values count does not match choices count"));
    invalidField = field;
    invalidField.choices = { std::string("bad\0choice", 10) };
    CHECK(rejectsWith(invalidField, isValidFormField, "form field choice string is invalid"));
    invalidField = field;
    invalidField.choices = { "One" };
    invalidField.exportValues = { std::string("bad\0export", 10) };
    CHECK(rejectsWith(invalidField, isValidFormField, "form field export value string is invalid"));
    invalidField = field;
    invalidField.currentChoices.assign(::paperbox::limit::MaxFormSelectedIndices + 1, 0);
    CHECK(rejectsWith(invalidField, isValidFormField, "form field selected choices count exceeds limit"));
    invalidField = field;
    invalidField.maximumLength = -1;
    CHECK(rejectsWith(invalidField, isValidFormField, "negative text maximum length"));

    CHECK(isValidFormValue(FormValue { FormTextValue { "text" } }));
    for (const auto& badText : { std::string("\xff", 1),
                                 std::string("bad\0text", 8),
                                 std::string(::paperbox::limit::MaxFormFieldStringBytes + 1, 't') }) {
        const FormValue value { FormTextValue { badText } };
        CHECK(rejectsWith(value, isValidFormValue, "invalid form text value"));
    }
    const FormValue tooManyChoices {
        FormChoiceSelection { std::vector<int>(::paperbox::limit::MaxFormSelectedIndices + 1, 0) }
    };
    CHECK(rejectsWith(tooManyChoices, isValidFormValue, "selected indices count exceeds limit"));
    CHECK(rejectsWith(FormValue { FormChoiceSelection { { -1 } } }, isValidFormValue, "negative choice index"));
    for (const auto& badText : { std::string("\xff", 1),
                                 std::string("bad\0custom", 10),
                                 std::string(::paperbox::limit::MaxFormFieldStringBytes + 1, 'c') }) {
        const FormValue value { FormChoiceCustomText { badText } };
        CHECK(rejectsWith(value, isValidFormValue, "invalid form choice custom text"));
    }

    LayersResponse layers;
    layers.generation = 1;
    layers.entries.resize(129);
    for (std::size_t i = 0; i < layers.entries.size(); ++i) {
        layers.entries[i].id = static_cast<std::int32_t>(i);
        layers.entries[i].name.assign(::paperbox::limit::MaxLayerNameBytes, 'l');
    }
    CHECK(!isValidLayersResponse(layers));

    SignOptions signOptions;
    signOptions.page = 0;
    signOptions.rectangle = { 0, 0, 0.5, 0.5 };
    std::string_view signReason;
    CHECK(isValidSignOptions(signOptions, &signReason));
    CHECK(signReason.empty());
    auto invalidSign = signOptions;
    invalidSign.page = -1;
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signing page index is negative"));
    invalidSign = signOptions;
    invalidSign.rectangle = { 0, 0, 1.1, 0.5 };
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signing rectangle is invalid"));
    invalidSign = signOptions;
    invalidSign.appearance.emblemImage = { 1 };
    CHECK(rejects(invalidSign, isValidSignOptions));
    invalidSign = signOptions;
    invalidSign.appearance.emblemImage.assign(33, 0);
    invalidSign.appearance.emblemImage[0] = 137;
    constexpr std::array<std::uint8_t, 15> pngHeader {
        80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'
    };
    std::copy(pngHeader.begin(), pngHeader.end(), invalidSign.appearance.emblemImage.begin() + 1);
    invalidSign.appearance.emblemImage[19] = 1;
    invalidSign.appearance.emblemImage[23] = 1;
    invalidSign.appearance.elements = static_cast<std::uint8_t>(SignatureElement::Logo);
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signature appearance contains both native and custom emblems"));
    invalidSign = signOptions;
    invalidSign.appearance.elements = 0x80;
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signing appearance contains unknown elements"));
    invalidSign = signOptions;
    invalidSign.certificateNickname.assign(::paperbox::limit::MaxTextBytes + 1, 'n');
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "certificate nickname exceeds limit"));
    invalidSign = signOptions;
    invalidSign.certificateSubjectCommonName = "\xff";
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "certificate subject contains invalid UTF-8"));
    invalidSign = signOptions;
    invalidSign.appearance.reason = std::string("bad\0reason", 10);
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signature reason contains embedded NUL"));
    invalidSign = signOptions;
    invalidSign.appearance.location = "\xff";
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signature location contains invalid UTF-8"));
    invalidSign = signOptions;
    invalidSign.appearance.signingDisplayDate = std::string("bad\0date", 8);
    CHECK(rejectsWith(invalidSign, isValidSignOptions, "signature date contains embedded NUL"));

    return 0;
}
