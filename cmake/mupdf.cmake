# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

option(PAPERBOX_USE_SYSTEM_MUPDF "Use the system MuPDF package instead of bundled MuPDF" OFF)
option(PAPERBOX_MUPDF_OPTIMIZED_BUILD "Build bundled MuPDF with the release profile (-O2)" ON)
option(ENABLE_FORM_JAVASCRIPT "Enable PDF form JavaScript support" ON)

set(PAPERBOX_MUPDF_CJK_FALLBACK "droidfull" CACHE STRING "Bundled engine CJK font profile")
set_property(CACHE PAPERBOX_MUPDF_CJK_FALLBACK PROPERTY STRINGS sourcehan droidfull droid none)
string(TOLOWER "${PAPERBOX_MUPDF_CJK_FALLBACK}" _paperbox_mupdf_cjk_fallback)
if(NOT _paperbox_mupdf_cjk_fallback MATCHES "^(sourcehan|droidfull|droid|none)$")
    message(FATAL_ERROR "Invalid PAPERBOX_MUPDF_CJK_FALLBACK: ${PAPERBOX_MUPDF_CJK_FALLBACK}")
endif()

if(PAPERBOX_USE_SYSTEM_MUPDF)
    # The bundled build is pinned to PAPERBOX_MUPDF_REQUIRED_VERSION; the system variant
    # uses whatever MuPDF the distribution provides, leaving any version floor to
    # the distributor's package dependencies.
    pkg_check_modules(PAPERBOX_MUPDF_SYSTEM REQUIRED IMPORTED_TARGET mupdf)
    set(PAPERBOX_ENGINE_CACHE_ID "${PAPERBOX_MUPDF_SYSTEM_VERSION}-system-vanilla")

    add_library(paperbox_mupdf_engine INTERFACE IMPORTED GLOBAL)
    set_target_properties(paperbox_mupdf_engine PROPERTIES
        INTERFACE_LINK_LIBRARIES PkgConfig::PAPERBOX_MUPDF_SYSTEM)
    set(PAPERBOX_MUPDF_BUILD_PROFILE system)
else()
    set(PAPERBOX_MUPDF_SOURCE_DIR "${PROJECT_SOURCE_DIR}/thirdparty/mupdf" CACHE PATH
        "Path to the pinned MuPDF source tree")
    if(NOT EXISTS "${PAPERBOX_MUPDF_SOURCE_DIR}/Makefile"
       AND PAPERBOX_MUPDF_SOURCE_DIR STREQUAL "${PROJECT_SOURCE_DIR}/thirdparty/mupdf"
       AND EXISTS "${PROJECT_SOURCE_DIR}/thirdparty/mupdf-${PAPERBOX_MUPDF_REQUIRED_VERSION}-source/Makefile")
        set(PAPERBOX_MUPDF_SOURCE_DIR "${PROJECT_SOURCE_DIR}/thirdparty/mupdf-${PAPERBOX_MUPDF_REQUIRED_VERSION}-source")
    endif()

    if(NOT EXISTS "${PAPERBOX_MUPDF_SOURCE_DIR}/Makefile"
       OR NOT EXISTS "${PAPERBOX_MUPDF_SOURCE_DIR}/include/mupdf/fitz/version.h")
        message(FATAL_ERROR
            "Bundled MuPDF source not found. Set PAPERBOX_MUPDF_SOURCE_DIR to the MuPDF ${PAPERBOX_MUPDF_REQUIRED_VERSION} source tree.")
    endif()

    file(STRINGS "${PAPERBOX_MUPDF_SOURCE_DIR}/include/mupdf/fitz/version.h" PAPERBOX_MUPDF_VERSION_LINE
        REGEX "^#define FZ_VERSION \"")
    string(REGEX MATCH "FZ_VERSION \"([0-9]+\\.[0-9]+\\.[0-9]+)\"" _ "${PAPERBOX_MUPDF_VERSION_LINE}")
    set(PAPERBOX_MUPDF_VERSION "${CMAKE_MATCH_1}")
    if(NOT PAPERBOX_MUPDF_VERSION VERSION_EQUAL PAPERBOX_MUPDF_REQUIRED_VERSION)
        message(FATAL_ERROR
            "MuPDF ${PAPERBOX_MUPDF_REQUIRED_VERSION} is required, found ${PAPERBOX_MUPDF_VERSION} in ${PAPERBOX_MUPDF_SOURCE_DIR}")
    endif()

    # Keep bundled fixes reproducible on a fresh source download and rerunnable
    # when multiple build directories share the same MuPDF tree.
    find_program(PAPERBOX_MUPDF_PATCH_EXECUTABLE NAMES patch REQUIRED)
    set(_paperbox_mupdf_patches
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-mobi-toc.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-ocr-font-release.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-parent-tree-lifetime.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.7-html-layout.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-html-table-pagination.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-html-media.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.7-html-image-width.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.7-html-image-float.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-html-background.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-css-attribute-selectors.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-form-autosize.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.5-radio-unison.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/mupdf-1.28.6-html-max-width.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_paperbox_mupdf_patches})
    foreach(_paperbox_mupdf_patch IN LISTS _paperbox_mupdf_patches)
        execute_process(
            COMMAND "${PAPERBOX_MUPDF_PATCH_EXECUTABLE}" -p1 --fuzz=0 --batch --forward --dry-run -i "${_paperbox_mupdf_patch}"
            WORKING_DIRECTORY "${PAPERBOX_MUPDF_SOURCE_DIR}"
            RESULT_VARIABLE _paperbox_mupdf_patch_result OUTPUT_QUIET ERROR_QUIET)
        if(_paperbox_mupdf_patch_result EQUAL 0)
            file(REAL_PATH "${PROJECT_SOURCE_DIR}" _paperbox_source_root)
            file(REAL_PATH "${PAPERBOX_MUPDF_SOURCE_DIR}" _paperbox_engine_root)
            string(FIND "${_paperbox_engine_root}/" "${_paperbox_source_root}/" _paperbox_engine_owned)
            if(NOT _paperbox_engine_owned EQUAL 0)
                message(FATAL_ERROR "External MuPDF sources must already include ${_paperbox_mupdf_patch}; Paperbox only patches sources inside its own tree")
            endif()
            execute_process(
                COMMAND "${PAPERBOX_MUPDF_PATCH_EXECUTABLE}" -p1 --fuzz=0 --batch --forward -i "${_paperbox_mupdf_patch}"
                WORKING_DIRECTORY "${PAPERBOX_MUPDF_SOURCE_DIR}"
                COMMAND_ERROR_IS_FATAL ANY)
        else()
            execute_process(
                COMMAND "${PAPERBOX_MUPDF_PATCH_EXECUTABLE}" -p1 --fuzz=0 --batch --reverse --dry-run -i "${_paperbox_mupdf_patch}"
                WORKING_DIRECTORY "${PAPERBOX_MUPDF_SOURCE_DIR}"
                RESULT_VARIABLE _paperbox_mupdf_patch_result OUTPUT_QUIET ERROR_QUIET)
            if(NOT _paperbox_mupdf_patch_result EQUAL 0)
                message(FATAL_ERROR "Could not apply or verify bundled MuPDF patch: ${_paperbox_mupdf_patch}")
            endif()
        endif()
    endforeach()

    find_program(PAPERBOX_MUPDF_MAKE_EXECUTABLE NAMES make gmake REQUIRED)
    find_program(PAPERBOX_MUPDF_NPROC_EXECUTABLE NAMES nproc REQUIRED)
    execute_process(
        COMMAND "${PAPERBOX_MUPDF_NPROC_EXECUTABLE}"
        OUTPUT_VARIABLE PAPERBOX_MUPDF_BUILD_JOBS
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE PAPERBOX_MUPDF_NPROC_RESULT)
    if(NOT PAPERBOX_MUPDF_NPROC_RESULT EQUAL 0 OR NOT PAPERBOX_MUPDF_BUILD_JOBS MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "nproc did not return a valid CPU count")
    endif()

    pkg_check_modules(PAPERBOX_MUPDF_FREETYPE REQUIRED IMPORTED_TARGET freetype2)
    pkg_check_modules(PAPERBOX_MUPDF_JPEG REQUIRED IMPORTED_TARGET libjpeg)
    pkg_check_modules(PAPERBOX_MUPDF_BROTLI REQUIRED IMPORTED_TARGET libbrotlidec libbrotlienc)

    if(PAPERBOX_MUPDF_OPTIMIZED_BUILD)
        set(PAPERBOX_MUPDF_BUILD_PROFILE release)
    else()
        set(PAPERBOX_MUPDF_BUILD_PROFILE debug)
    endif()

    set(PAPERBOX_MUPDF_BUILD_DIR "${PROJECT_BINARY_DIR}/mupdf/${PAPERBOX_MUPDF_REQUIRED_VERSION}/${PAPERBOX_MUPDF_BUILD_PROFILE}")
    if(ENABLE_FORM_JAVASCRIPT)
        set(PAPERBOX_MUPDF_USE_MUJS yes)
        # Keep JS and non-JS archives separate so toggling the option cannot
        # accidentally reuse MuPDF objects built with the other configuration.
        string(APPEND PAPERBOX_MUPDF_BUILD_DIR "/js")
    else()
        set(PAPERBOX_MUPDF_USE_MUJS no)
    endif()
    set(PAPERBOX_MUPDF_CORE_LIBRARY "${PAPERBOX_MUPDF_BUILD_DIR}/libmupdf.a")
    set(PAPERBOX_MUPDF_THIRD_LIBRARY "${PAPERBOX_MUPDF_BUILD_DIR}/libmupdf-third.a")
    set(PAPERBOX_MUPDF_THREADS_LIBRARY "${PAPERBOX_MUPDF_BUILD_DIR}/libmupdf-threads.a")

    set(_paperbox_mupdf_c_flags "${CMAKE_C_FLAGS}")
    set(_paperbox_mupdf_cxx_flags "${CMAKE_CXX_FLAGS}")
    if(CMAKE_BUILD_TYPE)
        string(TOUPPER "${CMAKE_BUILD_TYPE}" _paperbox_mupdf_build_type_suffix)
        set(_paperbox_mupdf_config_c_flags_variable "CMAKE_C_FLAGS_${_paperbox_mupdf_build_type_suffix}")
        set(_paperbox_mupdf_config_cxx_flags_variable "CMAKE_CXX_FLAGS_${_paperbox_mupdf_build_type_suffix}")
        set(_paperbox_mupdf_config_c_flags "${${_paperbox_mupdf_config_c_flags_variable}}")
        set(_paperbox_mupdf_config_cxx_flags "${${_paperbox_mupdf_config_cxx_flags_variable}}")
        if(_paperbox_mupdf_config_c_flags)
            string(APPEND _paperbox_mupdf_c_flags " ${_paperbox_mupdf_config_c_flags}")
        endif()
        if(_paperbox_mupdf_config_cxx_flags)
            string(APPEND _paperbox_mupdf_cxx_flags " ${_paperbox_mupdf_config_cxx_flags}")
        endif()
    endif()

    # MuPDF is an external build with its own warning policy. Forward useful
    # compiler and configuration flags, but keep the project's -W options on
    # project targets only. Linker forwarding flags such as -Wl,... are not
    # compiler warnings and remain available to MuPDF.
    foreach(_paperbox_mupdf_flags_variable IN ITEMS _paperbox_mupdf_c_flags _paperbox_mupdf_cxx_flags)
        separate_arguments(_paperbox_mupdf_flag_list UNIX_COMMAND "${${_paperbox_mupdf_flags_variable}}")
        set(_paperbox_mupdf_filtered_flag_list)
        foreach(_paperbox_mupdf_flag IN LISTS _paperbox_mupdf_flag_list)
            if(NOT _paperbox_mupdf_flag MATCHES "^-W" OR _paperbox_mupdf_flag MATCHES "^-Wl,")
                list(APPEND _paperbox_mupdf_filtered_flag_list "${_paperbox_mupdf_flag}")
            endif()
        endforeach()
        if(_paperbox_mupdf_filtered_flag_list)
            string(JOIN " " _paperbox_mupdf_filtered_flags ${_paperbox_mupdf_filtered_flag_list})
        else()
            set(_paperbox_mupdf_filtered_flags "")
        endif()
        set(${_paperbox_mupdf_flags_variable} "${_paperbox_mupdf_filtered_flags}")
    endforeach()

    # LTO can remove fz_var calls that protect MuPDF's setjmp/longjmp cleanup.
    # Disable it only for the external build; project targets retain their LTO policy.
    string(APPEND _paperbox_mupdf_c_flags " -fno-lto")
    string(APPEND _paperbox_mupdf_cxx_flags " -fno-lto")

    # Makefile:25 places XCFLAGS at the front of CFLAGS, so this bundled
    # HarfBuzz include wins over the system HarfBuzz include that FreeType's
    # freetype2.pc (Requires.private: harfbuzz) injects via SYS_FREETYPE_CFLAGS
    # into THIRD_CFLAGS. Without it, core html-layout.o compiles against the
    # un-renamed system hb.h while the bundled HarfBuzz defines fzhb_*, which
    # breaks the link.
    set(_paperbox_mupdf_cxx_flags "-I${PAPERBOX_MUPDF_SOURCE_DIR}/thirdparty/harfbuzz/src ${_paperbox_mupdf_cxx_flags}")

    set(_paperbox_mupdf_xcflags
        "-DFZ_ENABLE_CBZ=0"
        "-DFZ_ENABLE_IMG=0"
        "-DFZ_ENABLE_FB2=0"
        "-DFZ_ENABLE_MOBI=1"
        "-DFZ_ENABLE_TXT=0"
        "-DFZ_ENABLE_OFFICE=0"
        "-DFZ_ENABLE_MD=0"
        "-DFZ_ENABLE_DOCX_OUTPUT=0"
        "-DFZ_ENABLE_ODT_OUTPUT=0")
    # CJK fallback maps to MuPDF's TOFU font-selection flags; the make build
    # reads XCFLAGS to filter the embedded font objects (Makefile FONT_BIN).
    if(_paperbox_mupdf_cjk_fallback STREQUAL "droidfull")
        list(APPEND _paperbox_mupdf_xcflags "-DTOFU_CJK_LANG")
    elseif(_paperbox_mupdf_cjk_fallback STREQUAL "droid")
        list(APPEND _paperbox_mupdf_xcflags "-DTOFU_CJK_EXT")
    elseif(_paperbox_mupdf_cjk_fallback STREQUAL "none")
        list(APPEND _paperbox_mupdf_xcflags "-DTOFU_CJK")
    endif()
    if(_paperbox_mupdf_c_flags)
        list(APPEND _paperbox_mupdf_xcflags "${_paperbox_mupdf_c_flags}")
    endif()
    list(PREPEND _paperbox_mupdf_xcflags "-I${PAPERBOX_MUPDF_SOURCE_DIR}/thirdparty/harfbuzz/src")
    string(JOIN " " _paperbox_mupdf_xcflags ${_paperbox_mupdf_xcflags})

    # Let Make check its object graph. Archive timestamps stay unchanged on a
    # no-op build; failed compiler recipes must not leave current targets behind.
    add_custom_target(paperbox_static_build
        BYPRODUCTS
            "${PAPERBOX_MUPDF_CORE_LIBRARY}"
            "${PAPERBOX_MUPDF_THIRD_LIBRARY}"
            "${PAPERBOX_MUPDF_THREADS_LIBRARY}"
        COMMAND
            "${CMAKE_COMMAND}" -E env
            "CFLAGS="
            "CXXFLAGS="
            "${PAPERBOX_MUPDF_MAKE_EXECUTABLE}"
            "--eval=.DELETE_ON_ERROR:"
            "--eval=${PAPERBOX_MUPDF_BUILD_DIR}/source/fitz/document-all.o: ${CMAKE_CURRENT_LIST_FILE}"
            -C "${PAPERBOX_MUPDF_SOURCE_DIR}"
            -j${PAPERBOX_MUPDF_BUILD_JOBS}
            "CC=${CMAKE_C_COMPILER}"
            "CXX=${CMAKE_CXX_COMPILER}"
            OUT=${PAPERBOX_MUPDF_BUILD_DIR}
            build=${PAPERBOX_MUPDF_BUILD_PROFILE}
            mujs=${PAPERBOX_MUPDF_USE_MUJS}
            tesseract=yes
            xps=yes
            extract=no
            archive=no
            barcode=no
            USE_SYSTEM_LIBS=yes
            USE_SYSTEM_HARFBUZZ=no
            USE_SYSTEM_OPENJPEG=no
            USE_SYSTEM_JBIG2DEC=no
            USE_SYSTEM_GUMBO=no
            USE_SYSTEM_TESSERACT=no
            USE_SYSTEM_LEPTONICA=no
            USE_SYSTEM_CURL=no
            USE_SYSTEM_LCMS2=no
            USE_CMARK_GFM=no
            "XCFLAGS=${_paperbox_mupdf_xcflags}"
            "XCXXFLAGS=${_paperbox_mupdf_cxx_flags}"
            libs
            libmupdf-threads
        DEPENDS
            "${PAPERBOX_MUPDF_SOURCE_DIR}/Makefile"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/Makerules"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/Makethird"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/include/mupdf/fitz/version.h"
            ${_paperbox_mupdf_patches}
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/fitz/ocr-device.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/pdf/pdf-clean-file.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/pdf/pdf-appearance.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/pdf/pdf-form.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/mobi.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/html-doc.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/html-parse.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/html-outline.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/html-layout.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/html-imp.h"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/css-apply.c"
            "${PAPERBOX_MUPDF_SOURCE_DIR}/source/html/css-parse.c"
        WORKING_DIRECTORY "${PAPERBOX_MUPDF_SOURCE_DIR}"
        VERBATIM
        COMMENT "Building bundled MuPDF ${PAPERBOX_MUPDF_VERSION} (${PAPERBOX_MUPDF_BUILD_PROFILE})"
    )

    # Model the archive's zlib dependency so CMake keeps zlib after its user,
    # even when another target also links zlib before MuPDF (ld.bfd --as-needed).
    add_library(paperbox_mupdf_core STATIC IMPORTED GLOBAL)
    set_target_properties(paperbox_mupdf_core PROPERTIES
        IMPORTED_LOCATION "${PAPERBOX_MUPDF_CORE_LIBRARY}"
        INTERFACE_LINK_LIBRARIES ZLIB::ZLIB)

    set(PAPERBOX_MUPDF_ENGINE_LINK_LIBRARIES
        "-Wl,--start-group"
        paperbox_mupdf_core
        "${PAPERBOX_MUPDF_THIRD_LIBRARY}"
        "${PAPERBOX_MUPDF_THREADS_LIBRARY}"
        "-Wl,--end-group"
        PkgConfig::PAPERBOX_MUPDF_FREETYPE
        PkgConfig::PAPERBOX_MUPDF_JPEG
        PkgConfig::PAPERBOX_MUPDF_BROTLI
        ZLIB::ZLIB
        Threads::Threads
        "${CMAKE_DL_LIBS}"
        m)

    add_library(paperbox_mupdf_engine INTERFACE IMPORTED GLOBAL)
    set_target_properties(paperbox_mupdf_engine PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${PAPERBOX_MUPDF_SOURCE_DIR}/include"
        INTERFACE_LINK_OPTIONS "-Wl,--gc-sections"
    INTERFACE_LINK_LIBRARIES "${PAPERBOX_MUPDF_ENGINE_LINK_LIBRARIES}")
    add_dependencies(paperbox_mupdf_engine paperbox_static_build)
endif()
