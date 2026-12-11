# Paperbox

Paperbox is a C++23 library for building document readers. The public API
opens, renders, inspects, edits, and exports documents in a sandboxed worker
process. Include `<paperbox/client.hpp>` and use
\ref paperbox::WorkerClient as the entry point for a reader session.

## Public API

- \ref paperbox::WorkerClient manages a worker session and one open document.
- \ref paperbox::model contains shared document, page, form, annotation,
  signature, and export values.
- \ref paperbox::Event is the variant returned by
  \ref paperbox::WorkerClient::takeEvents.
- \ref paperbox::RenderedFrame and \ref paperbox::RenderJob carry completed
  render output.
- \ref paperbox::nss::initializeNss and \ref paperbox::nss::makeSigningProvider
  provide optional NSS-backed certificate and signing helpers when the
  `Paperbox::nss` target is available.
- \ref paperbox::loadCachedOcr and \ref paperbox::measureCacheUsage manage
  persistent OCR and export caches.

The narrative API guide, usage examples, and build instructions live in
`API.md`, `README.md`, and `INSTALL.md` in the source distribution.
