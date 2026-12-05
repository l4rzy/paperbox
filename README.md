# Paperbox

Paperbox is a C++23 library for building document readers. It uses MuPDF to
process documents in a separate, sandboxed worker on Linux, with a native
client API for rendering and interacting with documents.

## Features

- Open PDF, EPUB, MOBI, DRM-free AZW3 and KFX, and XPS/OpenXPS from a path or
  memory. Read page geometry and labels, document metadata, fonts, and PDF
  attachments.
- Render full pages or tiles to RGBA8888. Read outlines, generate a PDF outline
  when needed, and resolve internal and external links.
- Extract positioned text and run background OCR. Manage the OCR, EPUB
  accelerator, and PDF outline caches.
- Configure rendering quality, viewing palettes, and ebook layout. Edit PDF
  annotations and form values, activate form buttons, and toggle PDF layers.
- Discover available export profiles, save PDF edits, flatten annotations,
  export pages to PDF, and convert supported ebooks to EPUB, AZW3, or Markdown.
  Background PDF export reports progress through the event queue.
- Sign PDFs with a caller-supplied CMS provider, or use the optional NSS library
  to select certificates, sign, and verify signatures.
- Observe worker status and sandbox protections, handle asynchronous events,
  and restore the reader session after a worker restart.

## Open and render a document

`WorkerClient` manages one worker session and one open document. This example
opens the PDF passed on the command line and renders its first page at 72 DPI.
The CMake target for the client library is `Paperbox::paperbox`.

```cpp
#include <cmath>
#include <iostream>
#include <paperbox/client.hpp>
#include <vector>

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "Usage: render-page document.pdf\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (!client.start({})) {
        std::cerr << "Could not start the Paperbox worker\n";
        return 1;
    }

    std::vector<paperbox::model::PageInfo> pages;
    const auto status = client.open(argv[1], {}, &pages);
    if (status == paperbox::model::OpenStatus::NeedsPassword) {
        std::cerr << "Document requires a password\n";
        return 1;
    }
    if (status != paperbox::model::OpenStatus::Success || pages.empty()) {
        std::cerr << "Could not open a document with pages\n";
        return 1;
    }

    const auto& geometry = pages.front().geometry;
    const auto width = static_cast<int>(std::ceil(geometry.widthPoints));
    const auto height = static_cast<int>(std::ceil(geometry.heightPoints));
    auto job = client.renderAsync(pages.front().number, width, height);
    auto result = job.take();
    if (!result.frame) {
        std::cerr << "Could not render the page\n";
        return 1;
    }

    const auto pixels = result.frame.pixels();
    std::cout << result.frame.width() << " x " << result.frame.height() << ", " << pixels.size()
              << " bytes of RGBA8888\n";
    if (!client.close()) {
        std::cerr << "Could not close the document\n";
        return 1;
    }
}
```

Keep a copy of the frame alive while your UI uses its pixel buffer, and use
`frame.stride()` to move between rows. For other formats, pass the matching
`DocumentType` to `open()`. For preloaded bytes, call `openData()`.

## Documentation

- [C++ API reference and usage examples](API.md)
- [Source layout and project history](src/README.md)
- [Tests and fixtures](test/README.md)

## License

Paperbox is licensed under the [GNU GPL v3.0 or later](COPYING).
MuPDF is licensed under the [GNU AGPL v3.0 or later](thirdparty/mupdf-COPYING).
Other bundled dependencies retain their licenses in [thirdparty/](thirdparty/).
