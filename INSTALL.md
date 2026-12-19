# Build and install Paperbox

## Host library

The host requires a C++23 compiler, CMake 3.20 or newer, Ninja, pkg-config,
Zlib, and libmd. Build the static library and run the host tests with:

```sh
make host
```

Use `make host-debug` to include IPC diagnostics.
Pass `CMAKE_ARGS="-DBUILD_SHARED_LIBS=ON"` to build shared libraries.

The C11 interface is installed as `<paperbox/paperbox.h>` and links through the
same `libpaperbox` library as the C++ client. The Rust crate in `rust/paperbox/`
builds on that C ABI using only the standard library. Point
`PAPERBOX_LIB_DIR` at the directory containing `libpaperbox.a` or
`libpaperbox.so` (or use a local `build/src/host` tree), and set
`PAPERBOX_LINK_KIND=static` or `shared` if needed:

```sh
PAPERBOX_LIB_DIR="$PWD/build/src/host" \
  cargo test --offline --locked --manifest-path rust/paperbox/Cargo.toml
```

## Worker and tests

The bundled worker build also requires the Rust toolchain, GNU Make, Patch,
and the FreeType, JPEG, and Brotli development libraries. The downloader
requires Python 3.12 or newer. The full preset uses NSS for PDF signatures and
Qt 6 Core, Gui, and Test for the worker regression suites. Install libseccomp
for seccomp support and English Tesseract language data for the OCR tests.
See the [CI dependency list](.github/scripts/dependencies.sh) for distribution
package names.

```sh
python3 script/download-mupdf.py
cargo fetch --locked --manifest-path src/worker/engine/kindle/Cargo.toml
make full
```

If English OCR data is installed outside `/usr/share/tessdata`, pass its
directory as `CMAKE_ARGS="-DTESSDATA_DIR=/path/to/tessdata"`.

The downloader fetches the pinned version and verifies its SHA-256 checksum
using [`cmake/mupdf.version`](cmake/mupdf.version). Re-extract the pinned archive
when upgrading a bundled source tree so CMake can apply the refreshed patches.
Set `PAPERBOX_MUPDF_SOURCE_DIR` to use another copy of the pinned source.
External copies must already contain the required patches. Set
`PAPERBOX_USE_SYSTEM_MUPDF=ON` to use the system MuPDF package.

Run `make release`, `make asan`, or `make coverage` for the corresponding
CMake presets. The coverage preset disables sandbox activation in the worker
so it can write LLVM profiles. The separate sandbox regression test exercises
activation in that build. The release preset builds shared host and NSS
libraries with SONAMEs `libpaperbox.so.1` and `libpaperbox-nss.so.1`.

Pass extra CMake flags through `CMAKE_ARGS` and CTest flags through
`CTEST_ARGS`. The default `make` builds the host, worker, NSS library,
and native tests in `build/`. Run `make test` to run those tests and set
`BUILD_DIR` to choose a different directory.

## Install and link

After `make release`, install the libraries, headers, and worker with:

```sh
cmake --install build/release
```

Set `CMAKE_INSTALL_PREFIX` at configure time to change the install location
and the worker path built into the host library. If needed, add the prefix to
the application's `CMAKE_PREFIX_PATH`.

```cmake
find_package(Paperbox CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Paperbox::paperbox)
```

Include `<paperbox/client.hpp>` for the C++ API or `<paperbox/paperbox.h>` for
the C11 ABI. For NSS support, build with `PAPERBOX_BUILD_NSS=ON`, add
`COMPONENTS nss` to `find_package`, and link `Paperbox::nss`. Applications can
also embed Paperbox with `add_subdirectory(paperbox)`. Enable
`PAPERBOX_BUILD_TESTING` to build Paperbox's tests in an embedded build.
