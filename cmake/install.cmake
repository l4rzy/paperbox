# SPDX-License-Identifier: GPL-3.0-or-later
include(CMakePackageConfigHelpers)
set(paperbox_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/Paperbox")
install(DIRECTORY include/paperbox DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(TARGETS paperbox_headers EXPORT PaperboxTargets)
install(EXPORT PaperboxTargets NAMESPACE Paperbox:: DESTINATION "${paperbox_package_dir}")
if(PAPERBOX_BUILD_NSS)
    install(EXPORT PaperboxNSSTargets NAMESPACE Paperbox:: DESTINATION "${paperbox_package_dir}")
endif()
configure_package_config_file(cmake/PaperboxConfig.cmake.in PaperboxConfig.cmake
    INSTALL_DESTINATION "${paperbox_package_dir}")
write_basic_package_version_file(PaperboxConfigVersion.cmake COMPATIBILITY ExactVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/PaperboxConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/PaperboxConfigVersion.cmake"
    DESTINATION "${paperbox_package_dir}")
install(FILES COPYING DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/paperbox")
