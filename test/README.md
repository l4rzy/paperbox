# Paperbox tests

The root build compiles every public header independently, including nested
`paperbox/model/` headers with only the public include root. Codec contracts pin
representative wire bytes, and boundary checks scan the public headers and private
common code as well as the host/worker sources.

The root build enables public header/contracts and native regression tests with
`PAPERBOX_BUILD_TESTING=ON`. Host builds register the host cache/file/frame/signing,
process/session, timeout, digest, encoding, C ABI contract, Rust contract,
boundary and codec/framing suites.
Worker builds additionally register host client/transport integration, worker link
boundary checks and offline Rust conversion tests. `benchmark_host` remains an
explicit build target and is not a CTest timing gate. The libFuzzer campaigns in
`fuzz/` retain their separate Clang/sanitizer build recipe.

`paperbox_capi_contract` compiles as C11 and exercises the C ABI ownership,
defaults, helpers, cache, client lifecycle, render jobs, and worker flow.
`paperbox_rust_contract` runs the offline Rust unit and integration tests through
the C ABI using `PAPERBOX_LIB_DIR` from the configured host build. ASan builds
also set `PAPERBOX_ASAN=1` so the Rust test binaries link the sanitizer runtime.

Run `cmake --build build` and `ctest --test-dir build --output-on-failure`.
IPC tests use a preflight runner: sandbox-denied Unix socket creation, sends or
binds return CTest skip code 77 with a diagnostic. Other errors fail. These skips
do not establish IPC correctness; the suites run unchanged when IPC is permitted.

To build the worker QtTest suites, install Qt 6 Core, Gui and Test and run:

```sh
cmake -S . -B build -DPAPERBOX_BUILD_WORKER=ON -DPAPERBOX_BUILD_QT_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

This adds document, page, signature, OCR, EPUB, MOBI, native protocol types,
runtime, worker startup and frame-pool suites and, on Linux, the sandbox suite.
Qt is a test-only
dependency; the option defaults to OFF and requires worker and test builds.
Use `ctest --test-dir build -L worker --output-on-failure` to run the worker group.
Individual QtTest cases skip socket operations denied by the execution sandbox;
the remaining cases in those suites still execute.

## Imported regression inventory

Copied from okular-mupdf-ng at commit
`bdb8bd4a0ef42466d4f06dbb4646d232247c719e`, preserving relative paths and fixture
licenses. Original tests remain in that project unchanged. `imported-tests.sha256`
records the exact initial imported contents; it is provenance, not a requirement
to preserve these files unchanged during later migration.

| Directory/file | Coverage |
|---|---|
| `host/` | Native host caches, files, process/session, signing, frames, client/transport, benchmark and original CMake recipe |
| `worker/` | Engine documents/pages/text/signatures/OCR/reflow, frame pools, runtime and shared-model/protocol validation |
| `fuzz/` | Shared codec/framing fuzzers, regression tests and their standalone CMake recipe |
| `security/` | Worker isolation, resource budgets and shared/host transport protections |
| `cmake/` | Worker/host link/include boundary checks and test helpers |
| `support/` | Fixtures, builders and IPC test helper |
| `pdf/`, `epub/`, `mobi/`, `xps/` | Document fixtures, generators, metadata and license files |

The imported transport suite runs with the worker QtTest suites. Its fixtures and
IPC helpers live in this repository. The native codec and model contract tests
also exercise the private shared contracts.

## Native document integration

`test_host_documents` runs the public C++ client against Paperbox's worker and
the fixtures in `test/`. It compares file and memory input and checks raster and
tile output, text, links, PDF passwords, annotation and form edits, layer
selection, and synchronous and background export.

```sh
ctest --test-dir build -R '^test_host_documents$' --output-on-failure
```
