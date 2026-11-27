# Native host layout

The `paperbox_host` target provides a Qt-free document-processing client. Its main
entry point is `<paperbox/client.hpp>` (`paperbox::WorkerClient`).

- `client/`: typed document facade and consumer events.
- `transport/`: serialized IPC connection, document session, and request deadlines.
- `runtime/`: worker process launch, supervision, memory inspection, and retry policy.
- `rendering/`: retained frame mappings, leases, cancellation, and render jobs.
- `io/`: staged inputs, owned file descriptors, and atomic output publication.
- `signing/`: signing provider contract, authorization, and protocol replies.
- `caching/`: native cache storage, formats, encoding, and cache identities.

All folders build into `paperbox_host` (`Paperbox::paperbox`). Public client types
use `paperbox`; implementation types use `paperbox::host`. Domain values
live in `include/paperbox/model/`; private wire models, codecs and transport
primitives live in `src/internal/`. Reader-owned Qt conversions and certificate
management stay outside this project.

The public `<paperbox/cache.hpp>` API exposes OCR lookup and storage, as well as
usage reporting, clearing, and age-based pruning for the OCR, EPUB accelerator,
and PDF TOC caches. Callers choose the cache root and when to prune. An empty
root disables caching. OCR uses UTF-8 identifiers and text, with normalized
rectangle coordinates. Lookup prefers an exact DPI hit, then 300 and 225 DPI
when higher than requested. An empty hit is preserved.

The OCR3 format uses big-endian magic/count fields, then a raw-size prefix and
zlib-compressed UTF-8 records (32-bit text lengths and four 64-bit coordinates).
Empty results contain only the eight-byte header. Limits are one million items,
64 MiB raw, and 8 MiB compressed; malformed files are discarded. The `v2.bin`
filename suffix separates this format from previous Qt cache files, which
remain readable as fallback entries for matching keys.
