# SPDX-License-Identifier: GPL-3.0-or-later
BUILD_DIR ?= build
CMAKE ?= cmake
CTEST ?= ctest
CMAKE_ARGS ?= -G Ninja
CTEST_ARGS ?=
PRESETS := host host-debug full release asan coverage

.DEFAULT_GOAL := all
.PHONY: all configure example docs test clean $(PRESETS)

all: configure
	+$(CMAKE) --build "$(BUILD_DIR)"

configure:
	$(CMAKE) -S . -B "$(BUILD_DIR)" -DPAPERBOX_BUILD_HOST=ON -DPAPERBOX_BUILD_WORKER=ON \
		-DPAPERBOX_BUILD_TESTING=ON -DPAPERBOX_BUILD_NSS=ON -DENABLE_BUILD_TREE_WORKER=ON $(CMAKE_ARGS)

example: all
	$(CMAKE) --install "$(BUILD_DIR)" --prefix "$(abspath $(BUILD_DIR))/example-prefix"
	$(CMAKE) -S example -B "$(BUILD_DIR)/example" -DCMAKE_PREFIX_PATH="$(abspath $(BUILD_DIR))/example-prefix"
	+$(CMAKE) --build "$(BUILD_DIR)/example"

docs:
	$(CMAKE) -S . -B "$(BUILD_DIR)" -DPAPERBOX_BUILD_DOCS=ON $(CMAKE_ARGS)
	+$(CMAKE) --build "$(BUILD_DIR)" --target docs

test: all
	$(CTEST) --test-dir "$(BUILD_DIR)" --output-on-failure $(CTEST_ARGS)

$(PRESETS):
	$(CMAKE) --preset "$@" $(CMAKE_ARGS)
	$(CMAKE) --build --preset "$@"
	$(CTEST) --preset "$@" $(CTEST_ARGS)

clean:
	+if [ -f "$(BUILD_DIR)/CMakeCache.txt" ]; then $(CMAKE) --build "$(BUILD_DIR)" --target clean; fi
