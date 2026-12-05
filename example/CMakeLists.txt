# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(PaperboxExamples LANGUAGES CXX)

find_package(Paperbox CONFIG REQUIRED)

foreach(example IN ITEMS render-page extract-attachments convert-epub epub-settings extract-text ocr-page fill-pdf-form)
    add_executable(${example} ${example}.cpp)
    target_link_libraries(${example} PRIVATE Paperbox::paperbox)
endforeach()
