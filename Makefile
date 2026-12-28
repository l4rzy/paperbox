# SPDX-License-Identifier: GPL-3.0-or-later
BUILD_DIR ?= build
CMAKE ?= cmake
CTEST ?= ctest
CLANG_FORMAT ?= clang-format
CMAKE_ARGS ?= -G Ninja
CTEST_ARGS ?=
FORMAT_DIRS := include src test example
FORMAT_FILES := $(shell find $(FORMAT_DIRS) -type f \( -name '*.c' -o -name '*.cc' -o -name '*.cpp' \
	-o -name '*.cxx' -o -name '*.h' -o -name '*.hh' -o -name '*.hpp' -o -name '*.hxx' \))
PRESETS := host host-debug full release asan coverage

.DEFAULT_GOAL := all
.PHONY: all configure example docs test format clean $(PRESETS)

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

format:
	$(CLANG_FORMAT) -i --style=file $(FORMAT_FILES)

$(PRESETS):
	$(CMAKE) --preset "$@" $(CMAKE_ARGS)
	$(CMAKE) --build --preset "$@"
	$(CTEST) --preset "$@" $(CTEST_ARGS)

clean:
	+if [ -f "$(BUILD_DIR)/CMakeCache.txt" ]; then $(CMAKE) --build "$(BUILD_DIR)" --target clean; fi
