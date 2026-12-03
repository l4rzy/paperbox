// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/export/formats.hpp"
#include "host/transport/request_timeout.hpp"
#include "internal/model/sandbox_status.hpp"
#include "internal/protocol/validation.hpp"
#include "internal/protocol/types.hpp"
#include <array>
#include <iostream>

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
    const std::array mimeCases{
        MimeCase{DocumentType::Djvu, "image/vnd.djvu", "image/vnd.djvu"},
        MimeCase{DocumentType::Djvu, "image/vnd.djvu+multipage", "image/vnd.djvu"},
        MimeCase{DocumentType::Djvu, "image/x-djvu", "image/vnd.djvu"},
        MimeCase{DocumentType::Djvu, "image/x.djvu", "image/vnd.djvu"},
        MimeCase{DocumentType::Epub, "application/epub+zip", "application/epub+zip"},
        MimeCase{DocumentType::Mobi, "application/x-mobipocket-ebook", "application/x-mobipocket-ebook"},
        MimeCase{DocumentType::Kindle, "application/vnd.amazon.mobi8-ebook", "application/vnd.amazon.mobi8-ebook"},
        MimeCase{DocumentType::Kindle, "application/x-mobi8-ebook", "application/vnd.amazon.mobi8-ebook"},
        MimeCase{DocumentType::Pdf, "application/pdf", "application/pdf"},
        MimeCase{DocumentType::Pdf, "application/x-pdf", "application/pdf"},
        MimeCase{DocumentType::Xps, "application/vnd.ms-xpsdocument", "application/vnd.ms-xpsdocument"},
        MimeCase{DocumentType::Xps, "application/xps", "application/vnd.ms-xpsdocument"},
        MimeCase{DocumentType::Xps, "application/oxps", "application/vnd.ms-xpsdocument"},
        MimeCase{DocumentType::Unknown, "application/octet-stream", "application/octet-stream"},
        MimeCase{DocumentType::Unknown, "application/PDF", "application/octet-stream"},
        MimeCase{DocumentType::Unknown, "", "application/octet-stream"},
    };
    for (const auto& row : mimeCases) {
        CHECK(documentTypeFromMime(row.input) == row.type);
        CHECK(documentTypeToMime(row.type) == row.canonical);
    }
    CHECK(documentTypeToMime(static_cast<DocumentType>(254)) == "application/octet-stream");
    CHECK(!isReflowableDocument(DocumentType::Djvu));
    CHECK(outputFormatsFor(DocumentType::Djvu).empty());

    struct ExportCase {
        DocumentType type;
        const char* format;
        ExportProfileId profile;
        bool async;
        bool supported;
    };

    const std::array cases{ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::Native, false, true},
                           ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::Native, true, false},
                           ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::Flattened, false, true},
                           ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::Print, false, true},
                           ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::WithReferences, false, false},
                           ExportCase{DocumentType::Epub, "azw3", ExportProfileId::Converted, false, true},
                           ExportCase{DocumentType::Epub, "epub", ExportProfileId::Converted, false, false},
                           ExportCase{DocumentType::Kindle, "epub", ExportProfileId::Converted, false, true},
                           ExportCase{DocumentType::Kindle, "azw3", ExportProfileId::Converted, false, false},
                           ExportCase{DocumentType::Mobi, "azw3", ExportProfileId::Converted, false, false},
                           ExportCase{DocumentType::Epub, "pdf", ExportProfileId::Print, false, true},
                           ExportCase{DocumentType::Mobi, "pdf", ExportProfileId::WithReferences, false, true},
                           ExportCase{DocumentType::Kindle, "pdf", ExportProfileId::SourceWithReferences, true, true},
                           ExportCase{DocumentType::Epub, "pdf", ExportProfileId::SourceWithReferences, false, false},
                           ExportCase{DocumentType::Epub, "pdf", ExportProfileId::WithReferences, true, false},
                           ExportCase{DocumentType::Unknown, "pdf", ExportProfileId::Print, false, false},
                           ExportCase{DocumentType::Pdf, "unknown", ExportProfileId::Native, false, false},
                           ExportCase{DocumentType::Pdf, "pdf", ExportProfileId::Invalid, false, false}};
    for (const auto& c : cases) {
        const auto formats = outputFormatsFor(c.type);
        const ExportOptions options{c.format, c.profile, {}, 0};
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
    ExportOptions options{"pdf", ExportProfileId::Print, {2, 0}, 1};
    CHECK(findExportProfile(formats, options, false, 3));
    options.pages = {3};
    CHECK(!findExportProfile(formats, options, false, 3));
    options.pages = {-1};
    CHECK(!isValidExportOptions(options));
    options.pages = {0, 0, 0, 0};
    CHECK(!findExportProfile(formats, options, false, 3));
    options.pages = {0};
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
         {ExportProfileId::Invalid, static_cast<ExportProfileId>(7), static_cast<ExportProfileId>(255)}) {
        options.profileId = profile;
        CHECK(!isValidExportOptions(options));
    }
    ExportRequest request{{1}, {}, {"pdf", ExportProfileId::Print, {}, 0}, false};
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
              ExportRequest{{1}, {}, {"epub", ExportProfileId::Converted, {}, 0}, false}) ==
          paperbox::internal::ipc::timeout::ExportMs);
    request.asynchronous = true;
    CHECK(::paperbox::host::requestTimeoutFor(request) == paperbox::internal::ipc::timeout::GenericOpMs);

    CHECK(!SandboxStatus{}.isFullyHardened());
    CHECK(isolation({}) == IsolationLevel::Unknown);
    for (const auto* platform : {"linux", "freebsd", "future-os"}) {
        SandboxStatus status{platform,
                             "platform-profile.v1",
                             {{"os.control", ProtectionCategory::Process, ProtectionState::Enforced, true, "1", {}},
                              {"os.optional", ProtectionCategory::Memory, ProtectionState::Unavailable, false, {}, {}}},
                             {}};
        CHECK(status.isFullyHardened());
        status.protections[0].id.clear();
        CHECK(!status.isFullyHardened());
        status.protections[0].id = "os.control";
        CHECK(isolation(status) == IsolationLevel::Full);
        for (const auto state : {ProtectionState::Unknown, ProtectionState::Unavailable, ProtectionState::Disabled,
                                 ProtectionState::Failed}) {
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
    SandboxStatus optionalOnly{
        "freebsd",
        "profile",
        {{"freebsd.capsicum", ProtectionCategory::Process, ProtectionState::Enforced, false, {}, {}}},
        {}};
    CHECK(!optionalOnly.isFullyHardened());
    CHECK(!optionalOnly.isPartiallyActive());
    CHECK(isolation(optionalOnly) == IsolationLevel::None);
    return 0;
}
