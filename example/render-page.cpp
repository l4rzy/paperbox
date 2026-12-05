// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <optional>
#include <paperbox/client.hpp>
#include <string_view>
#include <vector>

int main(int argc, char** argv)
{
    const bool renderTile = argc == 5 && std::string_view(argv[4]) == "--tile";
    if (argc != 4 && !renderTile) {
        std::cerr << "Usage: render-page WORKER INPUT.pdf OUTPUT.ppm [--tile]\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({.binary = argv[1]}); !started) {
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

    const auto& page = document->pages.front();
    const double width = page.geometry.widthPoints;
    const double height = page.geometry.heightPoints;
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) {
        std::cerr << "Invalid page dimensions\n";
        return 1;
    }
    const double scale = std::min(1.0, 1024.0 / std::max(width, height));
    const int fullWidth = static_cast<int>(std::max(1.0, std::ceil(width * scale)));
    const int fullHeight = static_cast<int>(std::max(1.0, std::ceil(height * scale)));

    // Tile coordinates are measured from the top left of the full render in pixels.
    std::optional<paperbox::model::RenderTile> tile;
    if (renderTile)
        tile = paperbox::model::RenderTile{fullWidth / 4, fullHeight / 4, std::max(1, fullWidth / 2),
                                           std::max(1, fullHeight / 2)};
    auto job = client.renderAsync({
        .page = page.number,
        .width = fullWidth,
        .height = fullHeight,
        .tile = tile,
        .documentEpoch = document->documentEpoch,
    });
    const auto rendered = job.takeResult();
    if (!rendered) {
        std::cerr << rendered.error().message << '\n';
        return 1;
    }

    // The frame owns its RGBA8888 mapping and remains readable after the worker stops.
    client.stop();
    const auto& frame = rendered->frame;
    const auto pixels = frame.pixels();
    std::ofstream output(argv[3], std::ios::binary | std::ios::noreplace);
    if (!output) {
        std::cerr << "Could not create " << argv[3] << '\n';
        return 1;
    }
    output << "P6\n" << frame.width() << ' ' << frame.height() << "\n255\n";
    const auto pixelWidth = static_cast<std::size_t>(frame.width());
    std::vector<std::byte> rgb(pixelWidth * 3);
    for (int y = 0; y < frame.height(); ++y) {
        const auto row = pixels.subspan(static_cast<std::size_t>(y) * frame.stride(), pixelWidth * 4);
        for (std::size_t x = 0; x < pixelWidth; ++x)
            std::copy_n(row.data() + x * 4, 3, rgb.data() + x * 3);
        output.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    }
    output.close();
    if (!output) {
        std::cerr << "Could not write " << argv[3] << '\n';
        return 1;
    }
}
