# Native source layout

- `host/` implements the public `paperbox::WorkerClient`, process supervision,
  frame ownership, staged file publication, and caches. The worker session owns
  the serialized connection and document state. Its export and signing methods
  have separate implementation files.
- `capi/` implements the stable C11 ABI declared in `../include/paperbox/paperbox.h`.
  It converts owned C model structs and callbacks to the C++ client and model types.
- `worker/` contains the sandbox, IPC dispatch, and format engines. The command
  service owns open-document state and delegates engine operations to the active
  backend. Its export and signing handlers have separate implementation files.
- `internal/model/` implements document validation and export rules shared by
  the host and worker. `internal/protocol/` owns the private messages, codec,
  request validation, and diagnostics. Request validation calls the model rules.
- `internal/transport/` handles framing and descriptor transfers.
  `internal/nss/` implements optional host-side signing and verification.
- `../include/paperbox/` contains the public C++ API and `paperbox.h` C ABI for
  reader integrations. `../rust/paperbox/` provides the safe Rust binding layered
  on that C ABI.

The build-tree targets are `Paperbox::headers`, `Paperbox::paperbox`, and
`Paperbox::nss`. See the [installation guide](../INSTALL.md) for build presets and
[test/README.md](../test/README.md) for regression suites and fixtures.

## Source history

The original native implementation came from the `host`, `shared`, and
`worker` directories of okular-mupdf-ng at `bdb8bd4a0ef42466d4f06dbb4646d232247c719e`.
The engine and launcher were later synchronized to `1be70c3` (v0.6.5) and
adapted to Paperbox's host API. Paperbox maintains its own private wire contract,
currently revision 22.
