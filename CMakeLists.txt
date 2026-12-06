# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
cmake_minimum_required(VERSION 3.16)
project(NomenCode VERSION 1.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(nomencode
    src/ast.c
    src/config.c
    src/from_html.c
    src/from_md.c
    src/json.c
    src/main.c
    src/parser.c
    src/platform.c
    src/render_html.c
    src/render_md.c
    src/server.c
    src/template.c
    src/util.c
)

if(MSVC)
    target_compile_definitions(nomencode PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(nomencode PRIVATE /W4)
else()
    target_compile_definitions(nomencode PRIVATE _POSIX_C_SOURCE=200809L)
    target_compile_options(nomencode PRIVATE -Wall -Wextra)
    if(APPLE)
        target_compile_definitions(nomencode PRIVATE _DARWIN_C_SOURCE)
    endif()
endif()

if(WIN32)
    enable_language(RC)
    target_sources(nomencode PRIVATE src/nomencode.rc)
    target_include_directories(nomencode PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/brand")
    target_link_libraries(nomencode PRIVATE ws2_32)
endif()

install(TARGETS nomencode RUNTIME DESTINATION bin)
