<h1 align="center">Paperbox</h1>

<p align="center">
  <a href="https://sonarcloud.io/dashboard?id=l4rzy_paperbox">
  <img src="https://img.shields.io/sonar/quality_gate/l4rzy_paperbox?server=https%3A%2F%2Fsonarcloud.io&logo=sonarcloud&label=quality%20gate" alt="Quality Gate"></a>
  <a href="https://sonarcloud.io/dashboard?id=l4rzy_paperbox">
  <img src="https://img.shields.io/sonar/coverage/l4rzy_paperbox?server=https%3A%2F%2Fsonarcloud.io&logo=sonarcloud&label=coverage" alt="Coverage"></a>
</p>

Paperbox is a C++23 library for building document readers. It uses MuPDF to
process documents in a separate, sandboxed worker on Linux, with a native
client API for rendering and interacting with documents. A C11 ABI exposes the
same host functionality, and the Rust crate in `rust/paperbox/` provides a safe
Rust API layered on that C ABI.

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
  export pages to PDF, and convert supported ebooks to EPUB, AZW3, HTML, or Markdown.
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

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "Usage: render-page document.pdf\n";
        return 1;
    }

    paperbox::WorkerClient client;
    const auto started = client.startSession();
    if (!started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }

    const auto document = client.open(argv[1]);
    if (!document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }
    if (document->pages.empty()) {
        std::cerr << "Document has no pages\n";
        return 1;
    }

    const auto& page = document->pages.front();
    auto job = client.renderAsync({
        .page = page.number,
        .width = static_cast<int>(std::ceil(page.geometry.widthPoints)),
        .height = static_cast<int>(std::ceil(page.geometry.heightPoints)),
        .documentEpoch = document->documentEpoch,
    });
    auto result = job.takeResult();
    if (!result) {
        std::cerr << result.error().message << '\n';
        return 1;
    }

    const auto pixels = result->frame.pixels();
    std::cout << result->frame.width() << " x " << result->frame.height() << ", " << pixels.size()
              << " bytes of RGBA8888\n";
    if (!client.close()) {
        std::cerr << "Could not close the document\n";
        return 1;
    }
}
```

Keep a copy of the frame alive while your UI uses its pixel buffer, and use
`frame.stride()` to move between rows. The epoch in the render request
ties it to the document returned by `open()`. For other formats, set
`OpenOptions::type`. For preloaded bytes, call `openData()`.

## Documentation

- [C++ API reference and usage examples](API.md)
- [C API header](include/paperbox/paperbox.h) and [Rust crate](rust/paperbox/Cargo.toml)
- Generated Doxygen API reference: `make docs` (output in `build/doxygen/html`)
- [Buildable C++ examples](example/README.md)
- [Source layout and project history](src/README.md)
- [Tests and fixtures](test/README.md)

## License

Paperbox is licensed under the [GNU GPL v3.0 or later](COPYING).
MuPDF is licensed under the [GNU AGPL v3.0 or later](thirdparty/mupdf-COPYING).
Other bundled dependencies retain their licenses in [thirdparty/](thirdparty/).
