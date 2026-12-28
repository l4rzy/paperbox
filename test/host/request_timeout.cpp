// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/transport/request_timeout.hpp"
#include "internal/protocol/types.hpp"

#include <cstdio>
#include <vector>

int main()
{
    using paperbox::internal::protocol::ExportRequest;
    namespace timeout = paperbox::internal::ipc::timeout;

    struct Case {
        const char* name;
        ::paperbox::internal::protocol::RequestPayload request;
        int expected;
    };

    const std::vector cases {
        Case { "kindle-open",
               ::paperbox::internal::protocol::OpenRequest { .file = { },
                                                             .displayName = { },
                                                             .password = { },
                                                             .documentType = ::paperbox::model::DocumentType::Kindle,
                                                             .epubAccelerator = { } },
               timeout::ExportMs },
        Case { "epub-open",
               ::paperbox::internal::protocol::OpenRequest { .file = { },
                                                             .displayName = { },
                                                             .password = { },
                                                             .documentType = ::paperbox::model::DocumentType::Epub,
                                                             .epubAccelerator = { } },
               timeout::GenericOpMs },
        Case { "export-native",
               ExportRequest { .options = { "pdf", paperbox::model::ExportProfileId::Native } },
               timeout::GenericOpMs },
        Case { "export-converted",
               ExportRequest { .options = { "epub", paperbox::model::ExportProfileId::Converted } },
               timeout::ExportMs },
        Case {
            "export-print", ExportRequest { .options = { "pdf", paperbox::model::ExportProfileId::Print } }, 30'000 },
        Case { "export-flattened",
               ExportRequest { .options = { "pdf", paperbox::model::ExportProfileId::Flattened } },
               30'000 },
        Case { "export-submit",
               ExportRequest { .options = { "pdf", paperbox::model::ExportProfileId::SourceWithReferences },
                               .asynchronous = true },
               timeout::GenericOpMs },
        Case { "export-formats", ::paperbox::internal::protocol::OutputFormatsRequest { }, timeout::GenericOpMs },
        Case { "render", ::paperbox::internal::protocol::RenderRequest { }, timeout::RenderMs },
        Case { "ocr-submit", ::paperbox::internal::protocol::OcrPageRequest { }, timeout::OcrMs },
        Case { "ocr-result", ::paperbox::internal::protocol::OcrResultRequest { }, timeout::OcrMs },
        Case { "outline",
               ::paperbox::internal::protocol::SynopsisRequest { .generateFallback = false },
               timeout::GenericOpMs },
        Case {
            "generated-outline", ::paperbox::internal::protocol::SynopsisRequest { .generateFallback = true }, 30'000 },
        Case { "sign", ::paperbox::internal::protocol::SignRequest { }, timeout::SignMs },
        Case { "ping", ::paperbox::internal::protocol::PingRequest { }, timeout::GenericOpMs },
    };
    for (const auto& test : cases) {
        if (::paperbox::host::requestTimeoutFor(test.request) != test.expected) {
            std::fprintf(stderr, "incorrect request timeout: %s\n", test.name);
            return 1;
        }
    }
}
