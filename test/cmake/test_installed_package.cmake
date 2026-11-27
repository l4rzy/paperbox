# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)

set(config)
if(TEST_CONFIG)
    set(config --config "${TEST_CONFIG}")
endif()
set(consumer_build "${PACKAGE_TEST_DIR}/consumer/${TEST_GENERATOR}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${PACKAGE_TEST_DIR}/stage"
    "${CMAKE_COMMAND}" --install "${PAPERBOX_BINARY_DIR}" --prefix /paperbox ${config}
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/../installed"
    -B "${consumer_build}" "-DPAPERBOX_PREFIX=${PACKAGE_TEST_DIR}/stage/paperbox"
    "-DPACKAGE_INSTALL_DIR=${PACKAGE_INSTALL_DIR}"
    "-DLIBRARY_TYPE=${LIBRARY_TYPE}" "-DLIBRARY_SOVERSION=${LIBRARY_SOVERSION}"
    -G "${TEST_GENERATOR}" "-DCMAKE_CXX_COMPILER=${TEST_CXX_COMPILER}"
    "-DWITH_NSS=${WITH_NSS}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${consumer_build}" ${config}
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${consumer_build}"
    --output-on-failure -C "${TEST_CONFIG}" COMMAND_ERROR_IS_FATAL ANY)
