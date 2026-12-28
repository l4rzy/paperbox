// SPDX-License-Identifier: GPL-3.0-or-later

#include <iostream>
#include <paperbox/client.hpp>

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::cerr << "Usage: extract-text WORKER INPUT.pdf\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({ .binary = argv[1] }); !started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }
    const auto document = client.open(argv[2]);
    if (!document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }
    if (document->pages.empty()) {
        std::cerr << "Document has no pages\n";
        return 1;
    }

    // At 72 DPI the returned device-pixel coordinates equal PDF points.
    constexpr double dpi = 72;
    const auto boxes = client.extractPageText(document->pages.front().number, dpi, dpi, /*skipAnnots=*/true);
    if (!boxes) {
        std::cerr << boxes.error().message << '\n';
        return 1;
    }
    for (const auto& box : *boxes) {
        std::cout << box.text;
        if (box.endOfLine)
            std::cout << '\n';
    }
}
