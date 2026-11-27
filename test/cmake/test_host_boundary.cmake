# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

# Inject forbidden includes into isolated fixtures, never the working source tree.
file(MAKE_DIRECTORY "${FIXTURE_DIR}/host" "${FIXTURE_DIR}/internal" "${FIXTURE_DIR}/include/paperbox")
if(NOT DEFINED INCLUDE_SCOPE)
    set(INCLUDE_SCOPE host)
endif()
file(WRITE "${FIXTURE_DIR}/${INCLUDE_SCOPE}/forbidden.hpp" "${INCLUDE_TEXT}")
execute_process(COMMAND "${CMAKE_COMMAND}"
    "-DHOST_SOURCE_DIR=${FIXTURE_DIR}/host"
    "-DINTERNAL_SOURCE_DIR=${FIXTURE_DIR}/internal"
    "-DPUBLIC_INCLUDE_DIR=${FIXTURE_DIR}/include/paperbox"
    "-DDEPENDENCY_FILE=${DEPENDENCY_FILE}"
    "-DCONSUMER_PATH=${CONSUMER_PATH}"
    -P "${CMAKE_CURRENT_LIST_DIR}/check_host_boundary.cmake"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT "${output}${error}" MATCHES "${EXPECTED_ERROR}")
    message(FATAL_ERROR "Boundary failed to reject the injected dependency as expected: ${output}${error}")
endif()
