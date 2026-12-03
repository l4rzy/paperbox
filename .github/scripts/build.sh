#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

mode=${1:?expected package, asan, or coverage}
shift
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-4}
tessdata="$(find /usr/share -name eng.traineddata -print -quit)"
test -f "$tessdata"
case "$mode" in
    package)
        preset=release
        ;;
    asan|coverage)
        preset=$mode
        ;;
    *) exit 2 ;;
esac

cmake --preset "$preset" -B build/core -DCMAKE_INSTALL_PREFIX=/usr \
    "-DTESSDATA_DIR=${tessdata%/*}" "$@"
cmake --build build/core --parallel "$jobs"
ctest --preset "$preset" --test-dir build/core --parallel "$jobs" --output-junit "$PWD/build/core-tests.xml"
