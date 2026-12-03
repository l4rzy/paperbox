# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

# ---------------------------------------------------------------------------
# paperbox-worker: sandboxed worker executable
#
# IMPORTANT: This target MUST NOT link against Okular::Core, Qt GUI, or any
# KF6 library. It is the isolated MuPDF capability process.
# ---------------------------------------------------------------------------

find_program(CARGO_EXECUTABLE cargo REQUIRED)
set(BOKO_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/engine/kindle/Cargo.toml")
set(BOKO_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/boko")
set(BOKO_LIBRARY "${BOKO_TARGET_DIR}/release/libpaperbox_boko.a")
file(GLOB_RECURSE BOKO_SOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/thirdparty/boko/src/*.rs")
add_custom_command(OUTPUT "${BOKO_LIBRARY}"
    COMMAND "${CARGO_EXECUTABLE}" build --offline --locked --release
        --manifest-path "${BOKO_MANIFEST}" --target-dir "${BOKO_TARGET_DIR}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/engine/kindle"
    DEPENDS "${BOKO_MANIFEST}" "${CMAKE_CURRENT_SOURCE_DIR}/engine/kindle/Cargo.lock"
        "${CMAKE_CURRENT_SOURCE_DIR}/engine/kindle/src/lib.rs"
        "${PROJECT_SOURCE_DIR}/thirdparty/boko/Cargo.toml" ${BOKO_SOURCES}
    VERBATIM)
add_custom_target(paperbox_boko_build DEPENDS "${BOKO_LIBRARY}")
add_library(paperbox_boko STATIC IMPORTED GLOBAL)
set_target_properties(paperbox_boko PROPERTIES IMPORTED_LOCATION "${BOKO_LIBRARY}")
add_dependencies(paperbox_boko paperbox_boko_build)

set(paperbox_worker_core_SRCS
    runtime/command_service.cpp
    runtime/command_service_export.cpp
    runtime/command_service_signing.cpp
    runtime/frame_pool.cpp
    engine/document_base.cpp
    engine/document_factory.cpp
    engine/mupdf_helpers.cpp
    engine/theming/device.cpp
    engine/theming/palette.cpp
    engine/pdf/document.cpp
    engine/pdf/page.cpp
    engine/pdf/render.cpp
    engine/pdf/annotations.cpp
    engine/pdf/forms.cpp
    engine/pdf/signature.cpp
    engine/pdf/save.cpp
    engine/pdf/outline.cpp
    engine/pdf/generated_outline.cpp
    engine/pdf/layers.cpp
    engine/pdf/metadata.cpp
    engine/pdf/fonts.cpp
    engine/pdf/embedded.cpp
    engine/xps/document.cpp
    engine/xps/page.cpp
    engine/xps/render.cpp
    engine/xps/outline.cpp
    engine/xps/metadata.cpp
    engine/xps/fonts.cpp
    engine/xps/save.cpp
    engine/epub/document.cpp
    engine/epub/page.cpp
    engine/epub/render.cpp
    engine/epub/outline.cpp
    engine/epub/metadata.cpp
    engine/epub/fonts.cpp
    engine/epub/save.cpp
    engine/export/jobs.cpp
    engine/mobi/document.cpp
    engine/kindle/document.cpp
    engine/ocr/ocr.cpp
    engine/ocr/jobs.cpp
    engine/signer.cpp
    sys/sys.cpp
    sys/operation_budget.cpp
)

add_library(paperbox_worker_core OBJECT ${paperbox_worker_core_SRCS})
target_compile_features(paperbox_worker_core PUBLIC cxx_std_23)

target_include_directories(paperbox_worker_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..       # src/ root for private common headers
    ${PAPERBOX_GENERATED_INCLUDE_DIR}
)

target_link_libraries(paperbox_worker_core PRIVATE
    paperbox_mupdf_engine
)
target_link_libraries(paperbox_worker_core PUBLIC
    Threads::Threads
    paperbox_shared
    paperbox_boko
    ${CMAKE_DL_LIBS}
)

if(PAPERBOX_ENABLE_DJVU)
    pkg_check_modules(DJVU REQUIRED IMPORTED_TARGET ddjvuapi)
    target_sources(paperbox_worker_core PRIVATE engine/djvu/document.cpp engine/djvu/links.cpp engine/djvu/text.cpp)
    target_link_libraries(paperbox_worker_core PUBLIC PkgConfig::DJVU)
    target_compile_definitions(paperbox_worker_core PUBLIC PAPERBOX_HAVE_DJVU)
endif()

# The bundled MuPDF is built with tesseract enabled, so OCR is always available.
target_compile_definitions(paperbox_worker_core PRIVATE
    PAPERBOX_WORKER_USE_SYSTEM_MUPDF=$<BOOL:${PAPERBOX_USE_SYSTEM_MUPDF}>
    TESSDATA_DIR="${TESSDATA_DIR}"
    SIGNATURE_FONT_DIR="${SIGNATURE_FONT_DIR}"
)
if(ENABLE_FORM_JAVASCRIPT)
    target_compile_definitions(paperbox_worker_core PRIVATE PAPERBOX_WORKER_ENABLE_FORM_JAVASCRIPT)
endif()

add_executable(paperbox-worker
    main.cpp
    runtime/worker_server.cpp
    sys/sandbox.cpp
)
target_link_libraries(paperbox-worker PRIVATE
    paperbox_worker_core
    paperbox_mupdf_engine
)
set_target_properties(paperbox-worker PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

if(PAPERBOX_DEBUG_BUILD)
    target_link_libraries(paperbox_worker_core PUBLIC paperbox_ipc_debug)
endif()

target_include_directories(paperbox-worker PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}          # worker/ headers
    ${CMAKE_CURRENT_SOURCE_DIR}/..       # src/ root for private common headers
    ${PAPERBOX_GENERATED_INCLUDE_DIR}
    ${SECCOMP_INCLUDE_DIRS}
)

target_link_libraries(paperbox-worker PRIVATE
    ${SECCOMP_LIBRARIES}
)

if(SECCOMP_FOUND)
    target_compile_definitions(paperbox-worker PRIVATE PAPERBOX_HAVE_LIBSECCOMP)
endif()

option(PAPERBOX_DISABLE_WORKER_SANDBOX "Disable worker sandboxing for local diagnostics" OFF)
target_compile_definitions(paperbox-worker PRIVATE
    PAPERBOX_DISABLE_WORKER_SANDBOX=$<BOOL:${PAPERBOX_DISABLE_WORKER_SANDBOX}>
    TESSDATA_DIR="${TESSDATA_DIR}"
    SIGNATURE_FONT_DIR="${SIGNATURE_FONT_DIR}"
)

install(TARGETS paperbox-worker
    DESTINATION "${PAPERBOX_WORKER_INSTALL_DIR}"
)
