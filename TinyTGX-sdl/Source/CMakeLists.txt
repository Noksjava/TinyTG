cmake_minimum_required(VERSION 3.21)

project(tinytg_sdl VERSION 0.9.2 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(SDL3 3.2 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
find_path(QRENCODE_INCLUDE_DIR qrencode.h REQUIRED)
find_library(QRENCODE_LIBRARY NAMES qrencode REQUIRED)

add_executable(tinytg-sdl
    src/json.c
    src/main.c
    src/td_client.c
)

target_include_directories(tinytg-sdl PRIVATE ${QRENCODE_INCLUDE_DIR})
target_link_libraries(tinytg-sdl PRIVATE SDL3::SDL3 SDL3_image::SDL3_image-shared SDL3_ttf::SDL3_ttf ${QRENCODE_LIBRARY})
if(UNIX)
    target_link_libraries(tinytg-sdl PRIVATE m)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tinytg-sdl PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )
endif()
