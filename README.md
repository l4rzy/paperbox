# Paperbox

Paperbox is a C++23 library for building document readers. It uses MuPDF to
process documents in a separate, sandboxed worker on Linux, with a native
client API for rendering and interacting with documents.

## Features

- Open PDF, EPUB, MOBI, DRM-free Kindle books, and XPS/OpenXPS.
- Render pages and tiles, extract text, and run OCR.
- Edit PDF annotations and forms, export documents, and optionally sign and
  verify PDFs with NSS.

## Installation

See [INSTALL.md](INSTALL.md) for dependencies, build and test commands,
and CMake integration.

## Architecture

Applications use `paperbox::WorkerClient` to launch the worker and access
documents. The worker parses and renders documents. The host library manages
the connection, worker lifecycle, and rendered frames.

- [Public client API](include/paperbox/client.hpp)
- [Source layout and project history](src/README.md)
- [Tests and fixtures](test/README.md)

## License

Paperbox is licensed under the [GNU GPL v3.0 or later](COPYING).
MuPDF is licensed under the [GNU AGPL v3.0 or later](thirdparty/mupdf-COPYING).
Other bundled dependencies retain their licenses in [thirdparty/](thirdparty/).
