# Paperbox API

Include `<paperbox/client.hpp>` to use `paperbox::WorkerClient`. Public
document, page, and request types live in `paperbox::model`. The README has
a complete open-and-render example. [Client header](include/paperbox/client.hpp)
· [Model types](include/paperbox/model/types.hpp) · [README](README.md)

## C and Rust bindings

The C11 ABI is declared in [paperbox/paperbox.h](include/paperbox/paperbox.h)
and is exported by the same `Paperbox::paperbox` target as the C++ API. It
mirrors the client operations, model types, default constructors, validation
helpers, and cache helpers. C consumers compile with `-std=c11` and include the
installed `paperbox/` header directory.

- Status-returning functions take an optional `paperbox_error*`; inspect the
  returned `paperbox_status`, then call `paperbox_error_clear()` when done.
  Borrowed inputs such as strings, byte spans, and structs need to remain valid
  only for the duration of the call.
- Outputs own their allocations. Release them with the matching `_clear()`
  functions. `paperbox_rendered_page_clear()` releases the frame, while
  `paperbox_frame_clone()` creates an independent frame that can outlive the
  rendered page and originating client; destroy it with
  `paperbox_frame_destroy()`.
- Client calls are thread-safe. The wakeup callback runs on the I/O thread,
  must not reenter the client, and keeps its `user_data` alive until cleared or
  the client is destroyed. Replacing or clearing the wakeup waits for an active
  invocation to finish.
- The signing provider runs synchronously without client locks and must not
  reenter the client. It retains ownership of its `details` and `cms` buffers
  until `paperbox_client_sign_to_file()` returns.

The crate in [rust/paperbox](rust/paperbox/Cargo.toml) uses only the Rust
standard library and wraps the C ABI with RAII ownership, typed models, and
`Result` errors. The main entry point is `paperbox::Client`; frames, render jobs,
model types, and helpers are re-exported at the crate root, and the raw ABI is
available as `paperbox::ffi`. `build.rs` links the host library from
`PAPERBOX_LIB_DIR` (select `PAPERBOX_LINK_KIND=static` or `shared` when both
exist, and set `PAPERBOX_ASAN=1` for sanitizer builds), or discovers a local
`build/src/host` or `build/host/src/host` directory automatically.

```sh
PAPERBOX_LIB_DIR="$PWD/build/src/host" \
  cargo test --offline --locked --manifest-path rust/paperbox/Cargo.toml
```

## Worker lifecycle

| API | Contract |
| --- | --- |
| `startSession(LaunchOptions)` | Starts a fresh worker and waits for its handshake. Returns a structured error if executable discovery, launch, or the handshake fails. |
| `stop()` | Stops the worker, disables automatic recovery, and clears queued events. |
| `state()`, `isConnected()` | The client state is `Stopped`, `Ready`, `Recovering`, or `Failed`. The transport can be connected while the client is recovering. |
| `commitSessionReady()`, `commitSessionFailed()` | Report the outcome of restoring application-owned document state after an automatic restart. |
| `restartCount()`, `workerMemoryBytes()` | Report successful automatic restarts and current resident worker memory, when available. |
| `sandboxStatus()`, `engineVersion()`, `usesSystemMuPdf()` | Inspect the worker's reported sandbox protections and MuPDF build. |

`LaunchOptions::binary` can specify the worker executable. An empty path
searches configured locations and then `PATH`. Set `tessDataDirectories` to
add OCR language-data directories, `cacheRoot` to enable persistent worker
caches, or `bubblewrap` to select the Bubblewrap sandbox profile with an
explicit executable path. Set `PAPERBOX_SANDBOX=bwrap` to resolve `bwrap` on
`PATH` without changing the application. `PAPERBOX_SANDBOX=builtin` or an
unset variable selects the built-in sandbox; other values log a warning and
also select the built-in sandbox. An explicit `bubblewrap` path takes
precedence over the environment.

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
| `WorkerUnavailableEvent` | Call `startSession()` before restoring the session. |
| `PageLinksReadyEvent` | Apply the returned links only if `epoch` still matches `documentEpoch()`. Check `resourceLimited` and `error` before treating the results as complete. |
| `OcrDoneEvent` | Pass the matching `jobId` to `takeOcrResult()`. |
| `ExportProgressEvent` | Match the `jobId` and use `phase`, `completed`, `total`, and `error` to update export status. |

See [event.hpp](include/paperbox/event.hpp) and
[sandbox_status.hpp](include/paperbox/model/sandbox_status.hpp).

## Open and inspect a document

Call `open(path, options)` or `openData(bytes, options)`. Both return
`Result<OpenedDocument>`, which contains the page snapshots and their
`documentEpoch` on success. If the call returns `ErrorCode::PasswordRequired`,
set `OpenOptions::password` and retry. The default `OpenOptions::type` is
`DocumentType::Pdf`. Use `Epub`, `Mobi`, `Kindle`
(AZW3 or KFX), or `Xps` (XPS or OpenXPS) for the other supported formats.
`documentTypeFromMime()` and `documentTypeToMime()` map between the public
document types and MIME types. `openData()` borrows the byte span for the
duration of the call.

Each zero-based `PageInfo` contains geometry and any initial links, PDF
annotations, forms, and signature fields. Call `close()` to release the
active document and discard pending background export output.

The result APIs use `Result<T>`, an alias for
`std::expected<T, OperationError>`. Use `error().code` for decisions and
`error().message` for diagnostics. A successful `Result<void>` indicates
completion. [Result types](include/paperbox/result.hpp)

| API | What it returns |
| --- | --- |
| `getDocumentInfo(keys)` | Selected metadata keys, or all available keys for an empty list, plus page count, MIME type, and capability flags for saving changes, annotation editing, signing, and PDF layers. |
| `synopsis(allowHeuristic, generatedSynopsis)` | A hierarchical outline, with a generated PDF outline as a fallback when enabled. The optional output indicates whether the outline was generated. |
| `resolveLink(uri)` | A `ResolvedLink` describing an external URI, an internal page destination, or an unresolved target. Use the viewport coordinate mask to check which destination coordinates are present. |
| `fonts(page)` | Font metadata for one page, or the whole document for a negative page index. |
| `embeddedFiles()` | Attachments and their metadata. An empty vector means there are no attachments. `std::nullopt` indicates a failed query. Check `contentTooLarge` before using attachment bytes. |

Call `applySettings(DocumentSettings)` to apply rendering options and ebook
layout preferences to the worker session. Check its result to distinguish
invalid settings from an unavailable worker. Set ebook layout before opening.
To change pagination or CSS for an open ebook, set the new options and
reopen it to obtain updated page snapshots. Custom EPUB CSS is base64-encoded
UTF-8. The settings also cover antialiasing, image quality, cache size, idle
memory trimming, PDF overprint simulation, and PDF form JavaScript. Viewing
palettes affect on-screen rendering. Exports, printing, and OCR use the
original colors.

## Render pages and read text

- `renderAsync(PageRenderRequest)` submits work for a zero-based page.
  Width and height are the full-page pixel dimensions. For a tile, supply a
  `RenderTile` rectangle in those pixels with a top-left origin. Set
  `includeLinks` to request normalized link rectangles. A link error can
  accompany a usable frame.
- Pass the epoch from `OpenedDocument` in the render request to reject work
  with `ErrorCode::StaleDocument` if the document changes before it runs.
  A successful render reports the epoch of the document it used. Compare that
  epoch with the document your UI is displaying before applying the result.
  Epochs are local to a client, so compare values from the same client.
- `RenderJob` is move-only. Use `waitFor(timeout)` to poll for completion
  or cancellation, then call `takeResult()` once to consume the frame and
  epoch or receive a structured error.
  `cancel()` requests cancellation and wakes waiters. Dropping the job lets
  the render continue.
- `RenderedFrame` is copyable and holds an RGBA8888 pixel mapping. Use
  `width()`, `height()`, and the row `stride()` in bytes. Keep a frame
  alive while borrowing the `pixels()` span. The frame can outlive the client.
- `extractPageText(page, dpiX, dpiY, skipAnnots)` returns
  UTF-8 text with bounds in device pixels at the given DPI. A successful
  empty vector means no text was found.
- `submitOcrPage(page, language, dpi)` submits OCR against the retained
  document source and returns a job ID when accepted. Use a Tesseract language
  code such as `eng` and a DPI such as `paperbox::ocr::BalancedDpi`. After
  `OcrDoneEvent`, retrieve the result once with `takeOcrResult(jobId)`.
  An error from that call describes a retrieval failure. On successful
  retrieval, `OcrStatus` describes the recognition outcome. OCR bounds use
  normalized page coordinates with a top-left origin. `cancelOcrJobs()`
  requests cancellation of outstanding OCR jobs.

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

Call `queryOutputFormats()` on the open document. Each format lists its ID,
extensions, and profiles. Each profile describes representation, live or
original-source content, supported flags, whether it includes unsaved changes,
and the execution modes it supports. Use the returned capabilities when
presenting export options. A successful empty list means no formats are available.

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
const auto saved = client.exportToFile("edited.pdf", options);
```

`exportToFile()` returns success after the output is published.
`submitExport()` accepts an asynchronous original-source profile and
returns a job ID or a submission error. Only one background export can be pending per client.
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
