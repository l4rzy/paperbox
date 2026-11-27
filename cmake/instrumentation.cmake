# SPDX-License-Identifier: GPL-3.0-or-later

option(PAPERBOX_ENABLE_ASAN "Instrument Paperbox targets with AddressSanitizer" OFF)
option(PAPERBOX_ENABLE_COVERAGE "Instrument Paperbox targets for LLVM source coverage" OFF)

if(PAPERBOX_ENABLE_ASAN AND PAPERBOX_ENABLE_COVERAGE)
    message(FATAL_ERROR "Select either AddressSanitizer or LLVM coverage in a build directory")
endif()

# Directory flags apply to Paperbox CMake targets. The MuPDF Make and Cargo
# builds keep their own flags.
if(PAPERBOX_ENABLE_ASAN)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|GNU)$")
        message(FATAL_ERROR "PAPERBOX_ENABLE_ASAN requires Clang or GCC")
    endif()
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
elseif(PAPERBOX_ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^Clang$")
        message(FATAL_ERROR "PAPERBOX_ENABLE_COVERAGE requires Clang")
    endif()
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping -fprofile-update=atomic
        -funique-internal-linkage-names)
    add_link_options(-fprofile-instr-generate)
endif()
