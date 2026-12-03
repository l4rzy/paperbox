# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

include_directories("${PROJECT_SOURCE_DIR}/src")
include_directories(SYSTEM "${PROJECT_SOURCE_DIR}/thirdparty")

set(wrapped_host_library paperbox_host)
if(TARGET paperbox_host_test_static)
    set(wrapped_host_library paperbox_host_test_static)
endif()

add_executable(test_host_processmemory process_memory.cpp)
set_target_properties(test_host_processmemory PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_processmemory PRIVATE paperbox_host)
add_test(NAME test_host_processmemory COMMAND test_host_processmemory)
set_tests_properties(test_host_processmemory PROPERTIES LABELS "host" TIMEOUT 15)

add_executable(test_host_requesttimeout request_timeout.cpp)
set_target_properties(test_host_requesttimeout PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_requesttimeout PRIVATE paperbox_host)
add_test(NAME test_host_requesttimeout COMMAND test_host_requesttimeout)
set_tests_properties(test_host_requesttimeout PROPERTIES LABELS "host" TIMEOUT 15)

add_executable(test_host_renderedframe rendered_frame.cpp)
set_target_properties(test_host_renderedframe PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_include_directories(test_host_renderedframe PRIVATE ..)
target_link_libraries(test_host_renderedframe PRIVATE paperbox_host)
add_test(NAME test_host_renderedframe COMMAND test_host_renderedframe)
set_tests_properties(test_host_renderedframe PROPERTIES LABELS "host;security" TIMEOUT 15)

add_executable(test_host_files files.cpp)
set_target_properties(test_host_files PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_files PRIVATE ${wrapped_host_library})
target_link_options(test_host_files PRIVATE "LINKER:--wrap=write" "LINKER:--wrap=fsync" "LINKER:--wrap=rename")
add_test(NAME test_host_files COMMAND test_host_files)
set_tests_properties(test_host_files PROPERTIES LABELS "host;security" TIMEOUT 15)

add_executable(test_host_caching caching.cpp)
set_target_properties(test_host_caching PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_caching PRIVATE ${wrapped_host_library})
target_link_options(test_host_caching PRIVATE "LINKER:--wrap=pread")
add_test(NAME test_host_caching COMMAND test_host_caching)
set_tests_properties(test_host_caching PROPERTIES LABELS "host;security" TIMEOUT 15)

add_executable(test_host_signing signing.cpp)
set_target_properties(test_host_signing PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_signing PRIVATE paperbox_host)
add_test(NAME test_host_signing COMMAND test_host_signing)
set_tests_properties(test_host_signing PROPERTIES LABELS "host;security;signature" TIMEOUT 15)

include(../cmake/write_host_dependencies.cmake)
write_host_dependencies(paperbox_host "${CMAKE_CURRENT_BINARY_DIR}/dependencies.txt")
add_test(NAME test_host_boundary
    COMMAND ${CMAKE_COMMAND}
        -DHOST_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/host
        -DINTERNAL_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/internal
        -DPUBLIC_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/include/paperbox
        -DDEPENDENCY_FILE=${CMAKE_CURRENT_BINARY_DIR}/dependencies.txt
        -DCONSUMER_PATH=$<TARGET_FILE:paperbox_host_contract>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_host_boundary.cmake)
set_tests_properties(test_host_boundary PROPERTIES LABELS "host;security" TIMEOUT 15)

# Real transitive target edges verify the manifest traversal even when static
# linkage or --as-needed would discard the forbidden dependency at runtime.
add_library(host_boundary_qt_leaf INTERFACE)
target_link_libraries(host_boundary_qt_leaf INTERFACE Qt6Core) # Graph fixture; never linked into a consumer.
add_library(host_boundary_qt_indirect INTERFACE)
target_link_libraries(host_boundary_qt_indirect INTERFACE host_boundary_qt_leaf)
write_host_dependencies(host_boundary_qt_indirect "${CMAKE_CURRENT_BINARY_DIR}/qt-dependencies.txt")
add_library(host_boundary_plugin_indirect INTERFACE)
target_link_libraries(host_boundary_plugin_indirect INTERFACE paperbox_plugin_worker)
write_host_dependencies(host_boundary_plugin_indirect "${CMAKE_CURRENT_BINARY_DIR}/plugin-dependencies.txt")

add_library(host_boundary_nss_indirect INTERFACE)
target_link_libraries(host_boundary_nss_indirect INTERFACE nss3)
write_host_dependencies(host_boundary_nss_indirect "${CMAKE_CURRENT_BINARY_DIR}/nss-dependencies.txt")

foreach(scenario IN ITEMS qt_include plugin_include openssl_include nss_include
        internal_qt_include internal_nss_include public_nss_include public_qt_include public_worker_include
        qt_link plugin_link nss_link)
    set(dependency_file "${CMAKE_CURRENT_BINARY_DIR}/dependencies.txt")
    set(include_text "")
    set(include_scope host)
    set(expected_error "Host boundary source includes a forbidden dependency")
    if(scenario STREQUAL qt_include)
        set(include_text "#include <QImage>\n")
    elseif(scenario STREQUAL plugin_include)
        set(include_text "#include \"plugin/worker_client.hpp\"\n")
    elseif(scenario STREQUAL openssl_include)
        set(include_text "#include <openssl/evp.h>\n")
    elseif(scenario STREQUAL nss_include)
        set(include_text "#include <nsslowhash.h>\n")
    elseif(scenario STREQUAL internal_qt_include)
        set(include_scope internal)
        set(include_text "#include <QImage>\n")
    elseif(scenario STREQUAL internal_nss_include)
        set(include_scope internal)
        set(include_text "#include \"internal/nss/handles.hpp\"\n")
    elseif(scenario STREQUAL public_nss_include)
        set(include_text "#include <paperbox/nss/handles.hpp>\n")
    elseif(scenario STREQUAL public_qt_include)
        set(include_scope include/paperbox)
        set(include_text "#include <QImage>\n")
    elseif(scenario STREQUAL public_worker_include)
        set(include_scope include/paperbox)
        set(include_text "#include \"worker/engine/document_base.hpp\"\n")
    else()
        if(scenario STREQUAL qt_link)
            set(dependency_file "${CMAKE_CURRENT_BINARY_DIR}/qt-dependencies.txt")
        elseif(scenario STREQUAL nss_link)
            set(dependency_file "${CMAKE_CURRENT_BINARY_DIR}/nss-dependencies.txt")
        else()
            set(dependency_file "${CMAKE_CURRENT_BINARY_DIR}/plugin-dependencies.txt")
        endif()
        set(expected_error "Host target graph contains a forbidden dependency")
    endif()
    add_test(NAME test_host_boundary_rejects_${scenario}
        COMMAND ${CMAKE_COMMAND}
            -DFIXTURE_DIR=${CMAKE_CURRENT_BINARY_DIR}/fixtures/${scenario}
            "-DINCLUDE_TEXT=${include_text}"
            "-DINCLUDE_SCOPE=${include_scope}"
            "-DEXPECTED_ERROR=${expected_error}"
            -DDEPENDENCY_FILE=${dependency_file}
            -DCONSUMER_PATH=$<TARGET_FILE:paperbox_host_contract>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/test_host_boundary.cmake)
    set_tests_properties(test_host_boundary_rejects_${scenario} PROPERTIES LABELS "host;security" TIMEOUT 15)
endforeach()

# Explicit local microbenchmark; timing is never a test pass/fail condition.
add_executable(benchmark_host EXCLUDE_FROM_ALL benchmark.cpp)
set_target_properties(benchmark_host PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(benchmark_host PRIVATE ${wrapped_host_library})
target_link_options(benchmark_host PRIVATE "LINKER:--wrap=poll")

if(PAPERBOX_BUILD_WORKER)
add_executable(test_host_transport transport.cpp)
set_target_properties(test_host_transport PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_transport PRIVATE paperbox_host)
target_compile_definitions(test_host_transport PRIVATE
    WORKER_BUILD_PATH="$<TARGET_FILE:paperbox-worker>"
    TEST_PDF_PATH="${PROJECT_SOURCE_DIR}/test/pdf/layers.pdf")
add_dependencies(test_host_transport paperbox-worker)
paperbox_add_ipc_test(test_host_transport)
set_tests_properties(test_host_transport PROPERTIES LABELS "host;security;integration" TIMEOUT 60)

add_executable(test_host_client client.cpp)
set_target_properties(test_host_client PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_client PRIVATE paperbox_host)
target_compile_definitions(test_host_client PRIVATE
    WORKER_BUILD_PATH="$<TARGET_FILE:paperbox-worker>"
    TEST_PDF_PATH="${PROJECT_SOURCE_DIR}/test/pdf/layers.pdf")
add_dependencies(test_host_client paperbox-worker)
paperbox_add_ipc_test(test_host_client)
set_tests_properties(test_host_client PROPERTIES LABELS "host;integration;security" TIMEOUT 60)

add_executable(test_host_documents documents.cpp)
set_target_properties(test_host_documents PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_documents PRIVATE Paperbox::paperbox)
target_compile_definitions(test_host_documents PRIVATE PAPERBOX_TEST_DJVU=$<BOOL:${PAPERBOX_ENABLE_DJVU}>)
add_dependencies(test_host_documents paperbox-worker)
add_test(NAME test_host_documents
    COMMAND paperbox_ipc_runner $<TARGET_FILE:test_host_documents> $<TARGET_FILE:paperbox-worker>
        "${PROJECT_SOURCE_DIR}/test")
set_tests_properties(test_host_documents PROPERTIES LABELS "host;integration" SKIP_RETURN_CODE 77 TIMEOUT 60)

endif()

add_executable(test_host_ocrcache ocr_cache.cpp)
set_target_properties(test_host_ocrcache PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
target_link_libraries(test_host_ocrcache PRIVATE paperbox_host ZLIB::ZLIB)
add_test(NAME test_host_ocrcache COMMAND test_host_ocrcache)
set_tests_properties(test_host_ocrcache PROPERTIES LABELS "host;security" TIMEOUT 30)

foreach(suite IN ITEMS process session encoding)
    add_executable(test_host_${suite} ${suite}.cpp)
    set_target_properties(test_host_${suite} PROPERTIES AUTOMOC OFF AUTORCC OFF AUTOUIC OFF)
    target_link_libraries(test_host_${suite} PRIVATE paperbox_host)
    add_test(NAME test_host_${suite} COMMAND test_host_${suite})
    set_tests_properties(test_host_${suite} PROPERTIES LABELS "host;security" TIMEOUT 15)
endforeach()
