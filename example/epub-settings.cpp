// SPDX-License-Identifier: GPL-3.0-or-later

#include <iostream>
#include <paperbox/client.hpp>

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::cerr << "Usage: epub-settings WORKER INPUT.epub\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({ .binary = argv[1] }); !started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }

    namespace model = paperbox::model;
    model::DocumentSettings settings;
    settings.epub.fontSize = 16;
    settings.epub.pageSize = model::EpubPageSize::A5;
    settings.epub.lineSpacing = model::EpubLineSpacing::Sparse;
    settings.documentTheme = model::DocumentTheme::Dark;

    // Set the layout before opening so these page snapshots use the new pagination.
    if (const auto applied = client.applySettings(settings); !applied) {
        std::cerr << applied.error().message << '\n';
        return 1;
    }
    const auto document = client.open(argv[2], { .type = model::DocumentType::Epub });
    if (!document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }
    std::cout << document->pages.size() << " pages\n";
    if (!document->pages.empty()) {
        const auto& geometry = document->pages.front().geometry;
        std::cout << geometry.widthPoints << " x " << geometry.heightPoints << " pt\n";
    }
}
