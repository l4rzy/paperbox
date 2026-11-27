# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(paperbox_host STATIC
    caching/cache_file.cpp
    caching/cache_maintenance.cpp
    caching/epub_cache.cpp
    caching/ocr_cache.cpp
    caching/pdf_toc_cache.cpp
    client/worker_client.cpp
    io/files.cpp
    rendering/cancellation.cpp
    rendering/rendered_frame.cpp
    runtime/process.cpp
    runtime/process_memory.cpp
    signing/signing.cpp
    transport/worker_connection.cpp
    transport/worker_session.cpp
    transport/worker_session_export.cpp
    transport/worker_session_signing.cpp
)
add_library(Paperbox::paperbox ALIAS paperbox_host)
target_include_directories(paperbox_host PRIVATE ${PAPERBOX_GENERATED_INCLUDE_DIR})
set_target_properties(paperbox_host PROPERTIES
    EXPORT_NAME paperbox OUTPUT_NAME paperbox
    AUTOMOC OFF AUTORCC OFF AUTOUIC OFF POSITION_INDEPENDENT_CODE ON)
target_link_libraries(paperbox_host PUBLIC Paperbox::headers
    PRIVATE "$<BUILD_INTERFACE:paperbox_common>" Threads::Threads ZLIB::ZLIB PkgConfig::LIBMD)
target_compile_definitions(paperbox_host PRIVATE WORKER_INSTALL_PATH="${WORKER_INSTALL_PATH}")
if(PAPERBOX_BUILD_WORKER)
    target_compile_definitions(paperbox_host PRIVATE
        PAPERBOX_TESSDATA_DIR="${TESSDATA_DIR}" PAPERBOX_SIGNATURE_FONT_DIR="${SIGNATURE_FONT_DIR}")
endif()
if(ENABLE_BUILD_TREE_WORKER)
    target_compile_definitions(paperbox_host PRIVATE WORKER_BUILD_PATH="$<TARGET_FILE:paperbox-worker>")
endif()

if(PAPERBOX_DEBUG_BUILD)
    target_compile_definitions(paperbox_host PRIVATE PAPERBOX_DEBUG_ENABLED)
    target_sources(paperbox_host PRIVATE $<TARGET_OBJECTS:paperbox_ipc_debug_objects>)
endif()

install(TARGETS paperbox_host EXPORT PaperboxTargets)
