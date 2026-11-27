# SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
# SPDX-License-Identifier: GPL-3.0-or-later

foreach(source_dir IN ITEMS "${HOST_SOURCE_DIR}" "${INTERNAL_SOURCE_DIR}" "${PUBLIC_INCLUDE_DIR}")
    if(NOT IS_DIRECTORY "${source_dir}")
        message(FATAL_ERROR "Host boundary source directory is unavailable: ${source_dir}")
    endif()
    file(GLOB_RECURSE sources "${source_dir}/*.cpp" "${source_dir}/*.hpp"
        "${source_dir}/*.h" "${source_dir}/*.hpp.in")
    foreach(source IN LISTS sources)
        file(READ "${source}" contents)
        if(contents MATCHES "#[ \t]*include[ \t]*[<\"](Qt|Q[A-Za-z_]|q[a-z0-9_]+\\.h|K[A-Z]|(generator|plugin|worker|okular)/|[.][.]/(generator|plugin|worker)/)"
           OR contents MATCHES "(Qt|Okular|PaperboxOkular|paperbox::plugin|paperbox::generator)::"
           OR contents MATCHES "#[ \t]*include[ \t]*[<\"]openssl/")
            message(FATAL_ERROR "Host boundary source includes a forbidden dependency: ${source}")
        endif()
        # Allow native NSS headers only in the optional NSS implementation and API.
        file(RELATIVE_PATH relative "${source_dir}" "${source}")
        if(NOT (relative MATCHES "^nss/" AND
                (source_dir STREQUAL INTERNAL_SOURCE_DIR OR source_dir STREQUAL PUBLIC_INCLUDE_DIR))
           AND contents MATCHES "#[ \t]*include[ \t]*[<\"](([.][.]/)*((internal|paperbox)/)?nss/|nsslowhash[.]h|hasht[.]h|nss[.]h)")
            message(FATAL_ERROR "Host boundary source includes a forbidden dependency: ${source}")
        endif()
    endforeach()
endforeach()

if(NOT EXISTS "${DEPENDENCY_FILE}")
    message(FATAL_ERROR "Host dependency manifest is unavailable: ${DEPENDENCY_FILE}")
endif()
file(READ "${DEPENDENCY_FILE}" dependencies)
if(dependencies MATCHES "(Qt[0-9]|KF[0-9]|Okular|paperbox_plugin|paperbox_generator|okularGenerator|paperbox_worker|OpenSSL::|libcrypto|paperbox_nss|NSS|nss3|nssutil3|nspr4|freebl)")
    message(FATAL_ERROR "Host target graph contains a forbidden dependency:\n${dependencies}")
endif()

if(NOT EXISTS "${CONSUMER_PATH}")
    message(FATAL_ERROR "Native host consumer was not built: ${CONSUMER_PATH}")
endif()
find_program(LDD_EXECUTABLE ldd REQUIRED)
execute_process(COMMAND "${LDD_EXECUTABLE}" "${CONSUMER_PATH}"
    RESULT_VARIABLE status OUTPUT_VARIABLE dependencies ERROR_VARIABLE error)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Cannot inspect host consumer dependencies: ${error}")
endif()
if(dependencies MATCHES "(libQt[0-9]|libKF[0-9]|libOkular|libpaperbox_plugin|libpaperbox_generator|libcrypto|libpaperbox-nss|libnss3|libnssutil3|libnspr4|libfreebl3)")
    message(FATAL_ERROR "Host consumer links a forbidden dependency:\n${dependencies}")
endif()
