# Paperbox C++ API

Include `<paperbox/client.hpp>` to use `paperbox::WorkerClient`. Public
document, page, and request types live in `paperbox::model`. The README has
a complete open-and-render example. [Client header](include/paperbox/client.hpp)
· [Model types](include/paperbox/model/types.hpp) · [README](README.md)

## Worker lifecycle

| API | Contract |
| --- | --- |
| `start(LaunchOptions)` | Starts a fresh worker and waits for its handshake. Returns whether the handshake succeeded. |
| `stop()` | Stops the worker, disables automatic recovery, and clears queued events. |
| `state()`, `isConnected()` | The client state is `Stopped`, `Ready`, `Recovering`, or `Failed`. The transport can be connected while the client is recovering. |
| `commitSessionReady()`, `commitSessionFailed()` | Report the outcome of restoring application-owned document state after an automatic restart. |
| `restartCount()`, `workerMemoryBytes()` | Report successful automatic restarts and current resident worker memory, when available. |
| `sandboxStatus()`, `engineVersion()`, `usesSystemMuPdf()` | Inspect the worker's reported sandbox protections and MuPDF build. |

`LaunchOptions::binary` can specify the worker executable. An empty path
searches configured locations and then `PATH`. Set `tessDataDirectories` to
add OCR language-data directories, `cacheRoot` to enable persistent worker
caches, or `bubblewrap` to select the Bubblewrap sandbox profile with an
explicit executable path.

The client is thread-safe. Stop calling its methods before destroying it.
`setEventWakeup()` registers a short callback on the I/O thread. Have the
callback schedule work on the application thread, then call `takeEvents()`
there to drain the queue in delivery order. The callback must avoid calling
back into the client. Pass an empty callback to clear it. Replacing the
callback waits for an active invocation to finish.

| Event from `takeEvents()` | Application action |
| --- | --- |
| `OperationFailedEvent` | Use the error code and message to report the failure. Each operation still has its own return contract. |
| `WorkerDiedEvent` | Mark the reader session interrupted. `exitCode == -1` indicates unavailable process status. |
| `WorkerRestartedEvent` | Restore settings, reopen the document, rebuild page snapshots, and restore any application-tracked edits. Call `commitSessionReady()` after restoration or `commitSessionFailed()` if restoration fails. |
| `WorkerUnavailableEvent` | The worker needs an explicit `start()` before the application can restore the session. |
| `PageLinksReadyEvent` | Apply the returned links only if `epoch` still matches `documentEpoch()`. Check `resourceLimited` and `error` before treating the results as complete. |
| `OcrDoneEvent` | Pass the matching `jobId` to `ocrResult()`. |
| `ExportProgressEvent` | Match the `jobId` and use `phase`, `completed`, `total`, and `error` to update export status. |

See [event.hpp](include/paperbox/event.hpp) and
[sandbox_status.hpp](include/paperbox/model/sandbox_status.hpp).

## Open and inspect a document

Call `open(path, password, &pages, type)` or
`openData(bytes, password, &pages, type)`. Pass an empty password on the
first attempt and retry with a password on `OpenStatus::NeedsPassword`.
Both methods default to `DocumentType::Pdf`. Use `Epub`, `Mobi`, `Kindle`
(AZW3 or KFX), or `Xps` (XPS or OpenXPS) for the other supported formats.
`documentTypeFromMime()` and `documentTypeToMime()` map between the public
document types and MIME types. `openData()` borrows the byte span for the
duration of the call.

On `Success`, `pages` is replaced with zero-based `PageInfo` snapshots
containing geometry and any initial links, PDF annotations, forms, and
signature fields. Pass `nullptr` if you only need the open status. Call
`close()` to release the active document and discard pending background
export output.

| API | What it returns |
| --- | --- |
| `getDocumentInfo(keys)` | Selected metadata keys, or all available keys for an empty list, plus page count, MIME type, and capability flags for saving changes, annotation editing, signing, and PDF layers. |
| `synopsis(allowHeuristic, generatedSynopsis)` | A hierarchical outline, with a generated PDF outline as a fallback when enabled. The optional output indicates whether the outline was generated. |
| `resolveLink(uri)` | A `ResolvedLink` describing an external URI, an internal page destination, or an unresolved target. Use the viewport coordinate mask to check which destination coordinates are present. |
| `fonts(page)` | Font metadata for one page, or the whole document for a negative page index. |
| `embeddedFiles()` | Attachments and their metadata. An empty vector means there are no attachments. `std::nullopt` indicates a failed query. Check `contentTooLarge` before using attachment bytes. |

Call `setSettings(DocumentSettings)` to apply rendering options and ebook
layout preferences to the worker session. Set ebook layout before opening.
To change pagination or CSS for an open ebook, set the new options and
reopen it to obtain updated page snapshots. Custom EPUB CSS is base64-encoded
UTF-8. The settings also cover antialiasing, image quality, cache size, idle
memory trimming, PDF overprint simulation, and PDF form JavaScript. Viewing
palettes affect on-screen rendering. Exports, printing, and OCR use the
original colors.

## Render pages and read text

- `renderAsync(page, width, height, tile, includeLinks)` submits work for
  a zero-based page. Width and height are the full-page pixel dimensions.
  For a tile, supply a `RenderTile` rectangle in those pixels with a
  top-left origin. Request `includeLinks` to get normalized page link
  rectangles with the render result. A link error can accompany a usable frame.
- `RenderJob` is move-only. Use `waitFor(timeout)` to poll for completion
  or cancellation, then call `take()` once to consume the result.
  `cancel()` requests cancellation and wakes waiters. Dropping the job lets
  the render continue. A failed or cancelled render has an empty frame.
- `RenderedFrame` is copyable and holds an RGBA8888 pixel mapping. Use
  `width()`, `height()`, and the row `stride()` in bytes. Keep a frame
  alive while borrowing the `pixels()` span. The frame can outlive the client.
- `getTextBoxesForPage(page, dpiX, dpiY, skipAnnots, &success)` returns
  UTF-8 text with bounds in device pixels at the given DPI. Check `success`
  to distinguish an empty page from a failed extraction.
- `startOcrPage(page, language, dpi)` submits OCR against the retained
  document source and returns a job ID when accepted. Use a Tesseract language
  code such as `eng` and a DPI such as `paperbox::ocr::BalancedDpi`. After
  `OcrDoneEvent`, retrieve the result once with `ocrResult(jobId)`. Check
  its `OcrStatus` before using its UTF-8 text boxes. OCR bounds use normalized
  page coordinates with a top-left origin. `cancelOcrJobs()` requests
  cancellation of outstanding OCR jobs.

See [render_job.hpp](include/paperbox/render_job.hpp),
[frame.hpp](include/paperbox/frame.hpp), and
[ocr.hpp](include/paperbox/ocr.hpp).

## Edit PDF annotations, forms, and layers

- Use `PageInfo::annotations` to read PDF annotations. Pass normalized
  page bounds to `addAnnotation(page, annotation)` and retain its returned
  handle. Use the handle's `value`, or the `handle` from an extracted
  annotation, with `modifyAnnotation()` and `removeAnnotation()`.
  Pass `appearance = true` to `modifyAnnotation()` when requesting an
  appearance update. Handles belong to the active document session.
- Use `PageInfo::formFields` for widget handles and current values. Pass a
  handle and a value of the appropriate `FormValue` variant to
  `updateForm()`. Use `resetForm()` for field resets and reset buttons.
  Use `clickFormButton()` for JavaScript push buttons when form JavaScript
  is enabled. Use `FormUpdateResponse::affectedFields` to apply canonical
  values, including changes to related fields, and rerender `affectedPages`
  as needed.
- Call `layers()` to read the PDF optional-content tree. Pass the returned
  generation, entry ID, and desired selection to `setLayer()`. Replace your
  local tree with the response so related selection changes stay in sync.

This example updates a writable text field on the open PDF using its handle.

```cpp
const auto update = client.updateForm({fieldHandle, paperbox::model::FormTextValue{"Ada Lovelace"}});
```

To save edits, export with a profile that advertises
`includesUnsavedChanges`. The geometry helpers convert between
normalized top-left coordinates and bottom-left PDF user space.
[Geometry helpers](include/paperbox/model/geometry.hpp)

## Export a document

Query `outputFormats()` on the open document. Each format lists its ID,
extensions, and profiles. Each profile describes representation, live or
original-source content, supported flags, whether it includes unsaved changes,
and the execution modes it supports. Use the returned capabilities when
presenting export options.

Build `ExportOptions` with the advertised format and profile IDs. An empty
`pages` vector selects all pages. For profiles that support page selection,
specify ordered zero-based indices. Flags are requirements whose support
can be checked with `findExportProfile()` before submitting an export.
This example saves the open PDF and its edits to another file.

```cpp
const paperbox::model::ExportOptions options{
    .formatId = "pdf",
    .profileId = paperbox::model::ExportProfileId::Native,
    .pages = {},
    .flags = static_cast<std::uint32_t>(paperbox::model::ExportFlag::IncludeAnnotations),
};
const bool saved = client.exportDocument("edited.pdf", options);
```

`exportDocument()` returns success after the output is published.
`startExport()` accepts an asynchronous original-source profile and
returns a job ID. Only one background export can be pending per client.
Wait for its matching `ExportProgressEvent` with `ExportPhase::Succeeded`
before using the destination. A terminal `Failed` phase carries an error.

See [model/export.hpp](include/paperbox/model/export.hpp).

## Sign PDFs and verify signatures

`signToFile(options, provider, target)` signs a copy of the open PDF. Set
the page and normalized rectangle for a new widget, or identify an existing
signature widget with its PDF object number and page. The appearance options
control visible elements, reason, location, and optional images. Check
`SignResponse::result` and `details` for the outcome.

A [SigningProvider](include/paperbox/signing_provider.hpp) receives the
certificate nickname and SHA-256 digest of the PDF byte range and returns a
`CmsResult` containing DER-encoded detached CMS on success. The provider
runs on the I/O thread. It must finish within the operation budget and avoid
UI calls and client reentry.

The optional `Paperbox::nss` target exposes
[paperbox/nss.hpp](include/paperbox/nss.hpp). Use `initializeNss()` to
select the process-wide runtime. Signing requires a writable NSS database.
Use `signingCertificates()`, `signingCertificateCommonName()`, and
`checkSigningCertificatePassword()` for certificate selection, then pass
`makeSigningProvider(password)` to `signToFile()`.
`validateDocumentSignatures(client, pages, checkOcsp)` updates signature
fields in the page snapshots from the active document. Finish validation
before replacing the document or publishing the updated snapshots.

## Cache and helper APIs

- `loadCachedOcr()` and `storeCachedOcr()` use a cache root, document hash,
  zero-based page, language, and DPI. An empty root disables persistence.
  Lookup prefers the requested DPI, then higher supported DPIs in descending
  order. `std::nullopt` is a miss and an empty vector is a cached empty page.
  Cache entries retain the text and normalized bounds. [OCR cache API](include/paperbox/cache.hpp)
- `measureCacheUsage()`, `clearCaches()`, and `pruneCaches()` cover
  OCR, EPUB accelerator, and PDF outline caches.
  Inspect the returned error counts after maintenance.
- The model helpers expose resource and settings limits, validate encoded EPUB
  CSS and layer responses, and provide palette colors and RGB channel values.
  [Limits](include/paperbox/limits.hpp) · [Validation](include/paperbox/model/validation.hpp)
  · [Theme colors](include/paperbox/model/theme_colors.hpp)
- `FileDescriptor` provides move-only ownership of a POSIX descriptor.
  `paperbox::log::write()` emits timestamped diagnostics.
  [File descriptors](include/paperbox/file_descriptor.hpp) · [Logging](include/paperbox/logging.hpp)
- Applications that also call NSS directly can use Paperbox's NSS
  synchronization, certificate conversion, error formatting, and owning handles.
  [NSS database helpers](include/paperbox/nss/database.hpp) · [NSS handles](include/paperbox/nss/handles.hpp)
