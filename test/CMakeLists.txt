# SPDX-License-Identifier: GPL-3.0-or-later
# A separate translation unit per header catches accidental include-order needs.
file(GLOB_RECURSE public_headers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/include/paperbox/*.hpp")
set(cxx_sources "${CMAKE_CURRENT_SOURCE_DIR}/cpp_contract.cpp")
foreach(header IN LISTS public_headers)
    file(RELATIVE_PATH include_path "${PROJECT_SOURCE_DIR}/include/paperbox" "${header}")
    if(include_path MATCHES "^nss/" AND NOT PAPERBOX_BUILD_NSS)
        continue()
    endif()
    string(REPLACE "/" "_" name "${include_path}")
    set(cxx_source "${CMAKE_CURRENT_BINARY_DIR}/self_${name}.cpp")
    file(CONFIGURE OUTPUT "${cxx_source}" CONTENT "#include <paperbox/${include_path}>\n" @ONLY)
    if(include_path MATCHES "^nss/")
        list(APPEND nss_cxx_sources "${cxx_source}")
    else()
        list(APPEND cxx_sources "${cxx_source}")
    endif()
endforeach()
add_executable(paperbox_cpp_headers ${cxx_sources})
set_target_properties(paperbox_cpp_headers PROPERTIES
    CXX_STANDARD 23 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_link_libraries(paperbox_cpp_headers PRIVATE Paperbox::headers)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(paperbox_cpp_headers PRIVATE -Wall -Wextra -Werror -pedantic)
endif()
add_test(NAME paperbox_cpp_headers COMMAND paperbox_cpp_headers)

if(PAPERBOX_BUILD_HOST)
    add_executable(paperbox_host_contract host_contract.cpp)
    target_link_libraries(paperbox_host_contract PRIVATE Paperbox::paperbox)
    add_test(NAME paperbox_host_contract COMMAND paperbox_host_contract)
    # The external package consumer builds without instrumentation.
    if(NOT PAPERBOX_ENABLE_ASAN AND NOT PAPERBOX_ENABLE_COVERAGE AND NOT CMAKE_CROSSCOMPILING AND
       NOT IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}" AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
        add_test(NAME paperbox_installed_package
            COMMAND ${CMAKE_COMMAND}
                "-DPAPERBOX_BINARY_DIR=${PROJECT_BINARY_DIR}"
                "-DPACKAGE_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/installed/$<TARGET_PROPERTY:paperbox_host,TYPE>/$<CONFIG>"
                "-DPACKAGE_INSTALL_DIR=${paperbox_package_dir}"
                "-DLIBRARY_TYPE=$<TARGET_PROPERTY:paperbox_host,TYPE>"
                "-DLIBRARY_SOVERSION=${PAPERBOX_SOVERSION}"
                "-DWITH_NSS=${PAPERBOX_BUILD_NSS}"
                "-DTEST_CONFIG=$<CONFIG>"
                "-DTEST_GENERATOR=${CMAKE_GENERATOR}"
                "-DTEST_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_installed_package.cmake")
        set_tests_properties(paperbox_installed_package PROPERTIES LABELS host TIMEOUT 60)
    endif()

    add_executable(paperbox_input_contract input_contract.cpp)
    target_include_directories(paperbox_input_contract PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(paperbox_input_contract PRIVATE paperbox_host)
    add_test(NAME paperbox_input_contract COMMAND paperbox_input_contract)
endif()

function(paperbox_add_native_test target)
    add_executable(${target} ${ARGN})
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_link_libraries(${target} PRIVATE Paperbox::headers)
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/worker")
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -pedantic)
    endif()
    add_test(NAME ${target} COMMAND ${target})
endfunction()
paperbox_add_native_test(paperbox_model_contract model_contract.cpp)
if(PAPERBOX_BUILD_HOST)
    target_link_libraries(paperbox_model_contract PRIVATE paperbox_shared)
else()
    target_sources(paperbox_model_contract PRIVATE "${PROJECT_SOURCE_DIR}/src/internal/model/export.cpp")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    paperbox_add_native_test(paperbox_sandbox_disabled sandbox_disabled.cpp
        "${PROJECT_SOURCE_DIR}/src/worker/sys/sandbox.cpp")
    target_compile_definitions(paperbox_sandbox_disabled PRIVATE PAPERBOX_DISABLE_WORKER_SANDBOX=1 PAPERBOX_DEBUG_ENABLED)
endif()

# Reuse the native codec in host builds; header-only builds can opt in with
# an explicit dependency include root. Neither path downloads dependencies.
set(PAPERBOX_TEST_ZPP_INCLUDE_DIR "" CACHE PATH "Optional zpp include root for header-only codec tests")
if(PAPERBOX_BUILD_HOST)
    paperbox_add_native_test(paperbox_codec_contract codec_contract.cpp)
    target_link_libraries(paperbox_codec_contract PRIVATE paperbox_shared paperbox_ipc_debug Threads::Threads)
    paperbox_add_native_test(paperbox_capi_internal capi_internal.cpp)
    target_link_libraries(paperbox_capi_internal PRIVATE Paperbox::paperbox)
    paperbox_add_native_test(paperbox_capi_client_contract capi_client_contract.cpp)
    target_link_libraries(paperbox_capi_client_contract PRIVATE Paperbox::paperbox)
    paperbox_add_native_test(paperbox_ipc_debug_contract ipc_debug_contract.cpp)
    target_link_libraries(paperbox_ipc_debug_contract PRIVATE paperbox_ipc_debug)
elseif(PAPERBOX_TEST_ZPP_INCLUDE_DIR)
    if(NOT EXISTS "${PAPERBOX_TEST_ZPP_INCLUDE_DIR}/zpp/zpp_bits.h")
        message(FATAL_ERROR "PAPERBOX_TEST_ZPP_INCLUDE_DIR must contain zpp/zpp_bits.h")
    endif()
    find_package(Threads REQUIRED)
    paperbox_add_native_test(paperbox_codec_contract codec_contract.cpp
        "${PROJECT_SOURCE_DIR}/src/internal/protocol/zpp_codec.cpp"
        "${PROJECT_SOURCE_DIR}/src/internal/transport/ctrl_channel.cpp"
        "${PROJECT_SOURCE_DIR}/src/internal/transport/file_descriptor.cpp"
        "${PROJECT_SOURCE_DIR}/src/internal/transport/poll.cpp"
        "${PROJECT_SOURCE_DIR}/src/internal/logging/logging.cpp")
    target_include_directories(paperbox_codec_contract SYSTEM PRIVATE "${PAPERBOX_TEST_ZPP_INCLUDE_DIR}")
    target_link_libraries(paperbox_codec_contract PRIVATE paperbox_ipc_debug Threads::Threads)
endif()

if(PAPERBOX_BUILD_HOST)
    add_executable(paperbox_ipc_runner support/ipc_runner.cpp)
    target_compile_features(paperbox_ipc_runner PRIVATE cxx_std_23)
    function(paperbox_add_ipc_test name)
        add_test(NAME ${name} COMMAND paperbox_ipc_runner $<TARGET_FILE:${name}>)
        set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
    endfunction()

    add_executable(paperbox_capi_contract capi_contract.c)
    set_target_properties(paperbox_capi_contract PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(paperbox_capi_contract PRIVATE Paperbox::paperbox)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(paperbox_capi_contract PRIVATE -Wall -Wextra -Werror -pedantic)
    endif()
    if(PAPERBOX_BUILD_WORKER)
        target_compile_definitions(paperbox_capi_contract PRIVATE
            TEST_WORKER_BIN="$<TARGET_FILE:paperbox-worker>"
            TEST_PDF_PATH="${PROJECT_SOURCE_DIR}/test/pdf/layers.pdf")
        add_dependencies(paperbox_capi_contract paperbox-worker)
        paperbox_add_ipc_test(paperbox_capi_contract)
        set_tests_properties(paperbox_capi_contract PROPERTIES LABELS "host;integration" TIMEOUT 60)
    else()
        add_test(NAME paperbox_capi_contract COMMAND paperbox_capi_contract)
    endif()

    find_program(PAPERBOX_CARGO_EXECUTABLE cargo)
    if(PAPERBOX_CARGO_EXECUTABLE)
        set(rust_test_environment "PAPERBOX_LIB_DIR=$<TARGET_FILE_DIR:paperbox_host>")
        if(PAPERBOX_ENABLE_ASAN)
            list(APPEND rust_test_environment "PAPERBOX_ASAN=1")
        endif()
        add_test(NAME paperbox_rust_contract
            COMMAND "${PAPERBOX_CARGO_EXECUTABLE}" test --offline --locked
                --manifest-path "${PROJECT_SOURCE_DIR}/rust/paperbox/Cargo.toml"
                --target-dir "${PROJECT_BINARY_DIR}/rust")
        set_tests_properties(paperbox_rust_contract PROPERTIES
            ENVIRONMENT "${rust_test_environment}"
            TIMEOUT 120 LABELS "host")
    endif()

    add_subdirectory(host)
    if(PAPERBOX_BUILD_NSS)
        add_executable(test_nss_signatures nss/signatures.cpp ${nss_cxx_sources})
        set_target_properties(test_nss_signatures PROPERTIES AUTOMOC OFF)
        target_include_directories(test_nss_signatures PRIVATE "${PROJECT_SOURCE_DIR}/src/internal/nss")
        target_link_libraries(test_nss_signatures PRIVATE Paperbox::nss)
        add_test(NAME test_nss_signatures COMMAND test_nss_signatures)
        set_tests_properties(test_nss_signatures PROPERTIES LABELS "host;signature" TIMEOUT 30)
        if(PAPERBOX_BUILD_WORKER)
            add_dependencies(test_nss_signatures paperbox-worker)
            add_test(NAME test_nss_document_signatures
                COMMAND paperbox_ipc_runner $<TARGET_FILE:test_nss_signatures>
                    $<TARGET_FILE:paperbox-worker> "${CMAKE_CURRENT_SOURCE_DIR}/pdf")
            set_tests_properties(test_nss_document_signatures PROPERTIES
                LABELS "host;signature;integration" SKIP_RETURN_CODE 77 TIMEOUT 45)
        endif()
    endif()
    foreach(suite IN ITEMS codec framing)
        add_executable(test_ipc_fuzz_${suite} fuzz/${suite}_test.cpp fuzz/${suite}.cpp)
        target_link_libraries(test_ipc_fuzz_${suite} PRIVATE paperbox_shared Threads::Threads)
        if(suite STREQUAL "framing")
            paperbox_add_ipc_test(test_ipc_fuzz_${suite})
        else()
            add_test(NAME test_ipc_fuzz_${suite} COMMAND test_ipc_fuzz_${suite})
        endif()
        set_tests_properties(test_ipc_fuzz_${suite} PROPERTIES LABELS "shared;security" TIMEOUT 30)
    endforeach()
endif()
if(PAPERBOX_BUILD_WORKER)
    if(PAPERBOX_BUILD_QT_TESTS)
        find_package(Qt6 REQUIRED COMPONENTS Core Test)
        find_package(Qt6 REQUIRED COMPONENTS Gui)
        foreach(suite IN ITEMS document page signature ocr epub mobi native_types native_runtime test_main)
            add_executable(test_worker_${suite} worker/${suite}.cpp support/genpdf.cpp)
            target_compile_features(test_worker_${suite} PRIVATE cxx_std_23)
            target_include_directories(test_worker_${suite} PRIVATE
                "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/worker"
                "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/support" "${PAPERBOX_GENERATED_INCLUDE_DIR}")
            target_link_libraries(test_worker_${suite} PRIVATE Qt6::Core Qt6::Test Qt6::Gui paperbox_worker_core paperbox_mupdf_engine)
            set_target_properties(test_worker_${suite} PROPERTIES AUTOMOC ON)
            target_compile_definitions(test_worker_${suite} PRIVATE
                WORKER_BUILD_PATH="$<TARGET_FILE:paperbox-worker>"
                TEST_SIGNATURE_PDF_DIR="${CMAKE_CURRENT_SOURCE_DIR}/pdf"
                TEST_EPUB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/epub"
                TEST_MOBI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/mobi"
                TEST_XPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/xps"
                TEST_BUNDLED_MOBI_TOC=$<NOT:$<BOOL:${PAPERBOX_USE_SYSTEM_MUPDF}>>
                TEST_SYSTEM_MUPDF=$<BOOL:${PAPERBOX_USE_SYSTEM_MUPDF}>
                TEST_FORM_JAVASCRIPT=$<BOOL:${ENABLE_FORM_JAVASCRIPT}>
                FORM_JS_PDF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/pdf/form_javascript_calculation.pdf"
                FORM_JS_BUTTON_PDF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/pdf/form_javascript_button.pdf"
                FORM_JS_CONTROLS_PDF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/pdf/form_javascript_controls.pdf"
                FORM_JS_PARTIAL_ERROR_PDF_PATH="${CMAKE_CURRENT_SOURCE_DIR}/pdf/form_javascript_partial_error.pdf"
                TESSDATA_DIR="${TESSDATA_DIR}")
            add_dependencies(test_worker_${suite} paperbox-worker)
            add_test(NAME test_worker_${suite} COMMAND test_worker_${suite})
            set_tests_properties(test_worker_${suite} PROPERTIES LABELS "worker" TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endforeach()
        target_sources(test_worker_native_runtime PRIVATE "${PROJECT_SOURCE_DIR}/src/worker/runtime/worker_server.cpp")
        add_executable(test_worker_framepool worker/frame_pool.cpp
            "${PROJECT_SOURCE_DIR}/src/internal/transport/file_descriptor.cpp"
            "${PROJECT_SOURCE_DIR}/src/worker/runtime/frame_pool.cpp"
            "${PROJECT_SOURCE_DIR}/src/worker/sys/sys.cpp")
        target_compile_features(test_worker_framepool PRIVATE cxx_std_23)
        target_include_directories(test_worker_framepool PRIVATE
            "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/worker")
        target_link_libraries(test_worker_framepool PRIVATE Paperbox::headers Qt6::Core Qt6::Test)
        set_target_properties(test_worker_framepool PROPERTIES AUTOMOC ON)
        add_test(NAME test_worker_framepool COMMAND test_worker_framepool)
        set_tests_properties(test_worker_framepool PROPERTIES LABELS "worker" TIMEOUT 45)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_executable(test_security_transport security/transport.cpp)
            target_link_libraries(test_security_transport PRIVATE paperbox_shared paperbox_ipc_debug Qt6::Core Qt6::Test)
            target_include_directories(test_security_transport PRIVATE "${PAPERBOX_GENERATED_INCLUDE_DIR}")
            set_target_properties(test_security_transport PROPERTIES AUTOMOC ON)
            paperbox_add_ipc_test(test_security_transport)
            set_tests_properties(test_security_transport PROPERTIES LABELS "security" TIMEOUT 45)

            # This probe enforces limits incompatible with ASan.
            if(NOT PAPERBOX_ENABLE_ASAN)
                add_executable(test_security_sandbox security/sandbox.cpp
                    "${PROJECT_SOURCE_DIR}/src/worker/sys/sandbox.cpp"
                    "${PROJECT_SOURCE_DIR}/src/worker/sys/operation_budget.cpp")
                target_compile_features(test_security_sandbox PRIVATE cxx_std_23)
                target_compile_definitions(test_security_sandbox PRIVATE PAPERBOX_DISABLE_WORKER_SANDBOX=0)
                target_include_directories(test_security_sandbox PRIVATE
                    "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/worker" ${SECCOMP_INCLUDE_DIRS})
                target_link_libraries(test_security_sandbox PRIVATE Paperbox::headers Qt6::Core Qt6::Test ${SECCOMP_LIBRARIES})
                if(SECCOMP_FOUND)
                    target_compile_definitions(test_security_sandbox PRIVATE PAPERBOX_HAVE_LIBSECCOMP)
                endif()
                set_target_properties(test_security_sandbox PROPERTIES AUTOMOC ON)
                add_test(NAME test_security_sandbox COMMAND test_security_sandbox)
                set_tests_properties(test_security_sandbox PROPERTIES LABELS "worker;security" TIMEOUT 45)
            endif()
        endif()
    endif()
    add_test(NAME test_worker_link_boundary
        COMMAND ${CMAKE_COMMAND}
            -DWORKER_PATH=$<TARGET_FILE:paperbox-worker>
            -DWORKER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/worker
            -DINTERNAL_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/internal
            -DPUBLIC_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/include/paperbox
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_worker_link_boundary.cmake)
    add_test(NAME test_worker_kindle_conversion
        COMMAND "${CARGO_EXECUTABLE}" test --offline --locked --release
            --manifest-path "${PROJECT_SOURCE_DIR}/src/worker/engine/kindle/Cargo.toml"
            --target-dir "${PROJECT_BINARY_DIR}/src/worker/boko")
    set_tests_properties(test_worker_kindle_conversion PROPERTIES TIMEOUT 120 LABELS "worker")
endif()
