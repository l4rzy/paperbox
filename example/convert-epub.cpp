// SPDX-License-Identifier: GPL-3.0-or-later

#include <iostream>
#include <paperbox/client.hpp>
#include <string>

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::cerr << "Usage: convert-epub WORKER INPUT.epub OUTPUT.md\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({ .binary = argv[1] }); !started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }
    namespace model = paperbox::model;
    const auto document = client.open(argv[2], { .type = model::DocumentType::Epub });
    if (!document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }

    const auto formats = client.queryOutputFormats();
    if (!formats) {
        std::cerr << formats.error().message << '\n';
        return 1;
    }
    const model::ExportOptions options { .formatId = "md",
                                         .profileId = model::ExportProfileId::Converted,
                                         .pages = { } };
    std::string error;
    if (!model::findExportProfile(*formats, options, false, static_cast<int>(document->pages.size()), &error)) {
        std::cerr << error << '\n';
        return 1;
    }

    // A successful result means the output file has been published.
    if (const auto converted = client.exportToFile(argv[3], options); !converted) {
        std::cerr << converted.error().message << '\n';
        return 1;
    }
}
