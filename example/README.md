# Paperbox C++ examples

Each example is a small command-line program that uses the public
`Paperbox::paperbox` CMake target. Pass the path to a matching
`paperbox-worker` executable as the first argument.

## Build

From the repository root, run `make example` after setting up the
[worker dependencies](../INSTALL.md#worker-and-tests).

```sh
make example
```

This builds Paperbox, stages its CMake package, and builds the programs in
`build/example/`. The default worker is `build/src/worker/paperbox-worker`.

If Paperbox is already installed, use its installation prefix instead.

```sh
cmake -S example -B build/example -DCMAKE_PREFIX_PATH=/path/to/paperbox-install
cmake --build build/example
```

## Run

Run these commands from the repository root. Adjust `worker` if you use an
installed worker. If you set `BUILD_DIR` when running `make example`, replace
`build` in both the worker and example paths. The attachment example takes a
PDF containing embedded files and a directory that does not yet exist.

```sh
worker="$PWD/build/src/worker/paperbox-worker"
build/example/render-page "$worker" test/pdf/forms/application.pdf first-page.ppm
build/example/render-page "$worker" test/pdf/forms/application.pdf tile.ppm --tile
build/example/extract-attachments "$worker" with-attachments.pdf attachments
build/example/convert-epub "$worker" test/epub/linked.epub book.md
build/example/epub-settings "$worker" test/epub/linked.epub
build/example/extract-text "$worker" test/pdf/forms/application.pdf
build/example/ocr-page "$worker" test/pdf/ocr_images.pdf
build/example/fill-pdf-form "$worker" test/pdf/forms/application.pdf filled.pdf Name "Ada Lovelace"
```

`--tile` renders the middle half of the first page in each dimension, using
pixel coordinates relative to the full render. OCR uses English Tesseract
data by default. Pass another installed language code after the input path
to select it. The form example takes the field's fully qualified name and a
new output path.

| Example | What it shows |
| --- | --- |
| [Render a PDF page or tile](render-page.cpp) | Submit a render with the document epoch and write a PPM image using the frame's row stride. |
| [Extract PDF attachments](extract-attachments.cpp) | Read embedded files, skip entries that exceed the content limit, and write numbered files. |
| [Convert EPUB to Markdown](convert-epub.cpp) | Validate the advertised conversion profile before exporting. Choose a new output path to keep any existing file. |
| [Apply EPUB settings](epub-settings.cpp) | Set the font size, page size, and line spacing before opening the book, then print the resulting page count and dimensions. |
| [Extract PDF text](extract-text.cpp) | Read structured text from the first page and print it using the line-break markers. |
| [Recognize text with OCR](ocr-page.cpp) | Submit a job, wait for its `OcrDoneEvent`, and print the recognized text boxes with normalized coordinates. |
| [Fill a PDF form](fill-pdf-form.cpp) | Find a writable text field, update it by handle, and save the editable form with the native PDF profile. |

See the [C++ API reference](../API.md) for the full contracts.
