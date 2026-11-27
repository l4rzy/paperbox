# SPDX-License-Identifier: GPL-3.0-or-later
add_library(paperbox_common OBJECT
    internal/transport/ctrl_channel.cpp
    internal/transport/file_descriptor.cpp
    internal/transport/fd_channel.cpp
    internal/transport/poll.cpp
    internal/logging/logging.cpp
    internal/model/export.cpp
    internal/model/validation.cpp
    internal/protocol/validation.cpp
    internal/protocol/zpp_codec.cpp)
target_link_libraries(paperbox_common PUBLIC Paperbox::headers)
target_include_directories(paperbox_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(paperbox_common SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")
set_target_properties(paperbox_common PROPERTIES
    POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

# The worker and codec tests link these objects independently of the installed host library.
add_library(paperbox_shared STATIC EXCLUDE_FROM_ALL)
target_link_libraries(paperbox_shared PUBLIC paperbox_common)
add_subdirectory(host)
if(PAPERBOX_BUILD_NSS)
    add_subdirectory(internal/nss)
endif()
if(PAPERBOX_BUILD_WORKER)
    add_subdirectory(worker)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/allura/Allura-Regular.ttf"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/paperbox")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/allura/OFL.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/mupdf-COPYING"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/paperbox")
endif()
