# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
cmake_minimum_required(VERSION 3.16)
project(NomenCode VERSION 3.4 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(nomencode
    src/ast.c
    src/config.c
    src/daemon.c
    src/from_html.c
    src/from_md.c
    src/html.c
    src/json.c
    src/main.c
    src/net.c
    src/open.c
    src/parser.c
    src/platform.c
    src/render_html.c
    src/render_md.c
    src/server.c
    src/state.c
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

if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(nomencode PRIVATE Threads::Threads)
endif()

if(WIN32)
    enable_language(RC)
    target_sources(nomencode PRIVATE src/nomencode.rc)
    target_include_directories(nomencode PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/brand")
    target_link_libraries(nomencode PRIVATE ws2_32 user32 shell32 gdi32)

    add_executable(nomencode-open WIN32 src/win/open_main.c src/nomencode.rc)
    if(MSVC)
        target_compile_definitions(nomencode-open PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(nomencode-open PRIVATE /W4)
    else()
        target_compile_options(nomencode-open PRIVATE -Wall -Wextra)
    endif()
    target_include_directories(nomencode-open PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/brand")
    target_link_libraries(nomencode-open PRIVATE user32 shell32)
    install(TARGETS nomencode-open RUNTIME DESTINATION bin)
endif()

install(TARGETS nomencode RUNTIME DESTINATION bin)
