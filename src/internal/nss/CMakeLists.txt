# SPDX-License-Identifier: GPL-3.0-or-later
pkg_check_modules(PAPERBOX_NSS REQUIRED IMPORTED_TARGET GLOBAL nss)
add_library(paperbox_nss STATIC certificate_info.cpp runtime.cpp signing.cpp verification.cpp)
add_library(Paperbox::nss ALIAS paperbox_nss)
target_link_libraries(paperbox_nss PUBLIC Paperbox::paperbox PkgConfig::PAPERBOX_NSS)
target_include_directories(paperbox_nss PRIVATE "${PROJECT_SOURCE_DIR}/src")
set_target_properties(paperbox_nss PROPERTIES
    EXPORT_NAME nss OUTPUT_NAME paperbox-nss
    AUTOMOC OFF AUTORCC OFF AUTOUIC OFF POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF)
install(TARGETS paperbox_nss EXPORT PaperboxNSSTargets)
