#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

mode=${1:?expected package, asan, or coverage}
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

build_dir=build/core
if [[ "$mode" == coverage ]]; then
    build_dir=build/coverage
fi

cmake --preset "$preset" -B "$build_dir" -DCMAKE_INSTALL_PREFIX=/usr \
    "-DTESSDATA_DIR=${tessdata%/*}"
cmake --build "$build_dir" --parallel "$jobs"
ctest --preset "$preset" --test-dir "$build_dir" --parallel "$jobs" --output-junit "$PWD/${build_dir}-tests.xml"
