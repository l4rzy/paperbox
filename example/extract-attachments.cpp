// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <paperbox/client.hpp>
#include <string>
#include <system_error>

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::cerr << "Usage: extract-attachments WORKER INPUT.pdf NEW_DIRECTORY\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({ .binary = argv[1] }); !started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }
    if (const auto document = client.open(argv[2]); !document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }
    const auto attachments = client.embeddedFiles();
    if (!attachments) {
        std::cerr << "Could not read attachments\n";
        return 1;
    }
    if (attachments->empty()) {
        std::cout << "No attachments\n";
        return 0;
    }

    const std::filesystem::path directory = argv[3];
    std::error_code error;
    if (!std::filesystem::create_directory(directory, error)) {
        std::cerr << "Could not create " << directory << " (" << (error ? error.message() : "already exists") << ")\n";
        return 1;
    }
    for (std::size_t i = 0; i < attachments->size(); ++i) {
        const auto& attachment = (*attachments)[i];
        if (attachment.contentTooLarge) {
            std::cerr << "Attachment " << i + 1 << " exceeds the extraction limit\n";
            continue;
        }

        // Treat document-supplied names as labels. Generate our own output paths.
        const auto path = directory / ("attachment-" + std::to_string(i + 1));
        std::ofstream output(path, std::ios::binary | std::ios::noreplace);
        if (!attachment.data.empty())
            output.write(reinterpret_cast<const char*>(attachment.data.data()),
                         static_cast<std::streamsize>(attachment.data.size()));
        output.close();
        if (!output) {
            std::cerr << "Could not write " << path << '\n';
            return 1;
        }
        std::cout << path.filename() << "  " << std::quoted(attachment.name) << '\n';
    }
}
