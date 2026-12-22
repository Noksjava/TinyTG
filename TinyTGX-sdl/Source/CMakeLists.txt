cmake_minimum_required(VERSION 3.21)

project(tinytg_sdl VERSION 0.9.9 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Without a build type CMake compiles with no optimisation at all.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(TINYTG_TESTS "Build the TinyTG logic tests" OFF)

find_package(SDL3 3.2 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
find_path(QRENCODE_INCLUDE_DIR qrencode.h REQUIRED)
find_library(QRENCODE_LIBRARY NAMES qrencode REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MEDIA REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample rlottie zlib)

add_library(tinytg-core STATIC
    src/actions.c
    src/audio.c
    src/chat_actions.c
    src/clip.c
    src/compose.c
    src/console.c
    src/demo.c
    src/file_picker.c
    src/forward.c
    src/frame_stats.c
    src/motion.c
    src/input.c
    src/json.c
    src/layout.c
    src/media.c
    src/notify.c
    src/performance.c
    src/playback.c
    src/pixel_font.c
    src/profile.c
    src/requests.c
    src/state.c
    src/storage.c
    src/td_client.c
    src/text.c
    src/threads.c
    src/ui.c
    src/updates.c
    src/view_auth.c
    src/view_chats.c
    src/view_compose.c
    src/view_forward.c
    src/view_messages.c
    src/view_overlays.c
    src/view_playback.c
    src/view_profile.c
    src/view_settings.c
    src/view_threads.c
    src/viewer.c
)

target_compile_definitions(tinytg-core PUBLIC TINYTG_VERSION="${PROJECT_VERSION}")
target_include_directories(tinytg-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${QRENCODE_INCLUDE_DIR})
target_link_libraries(tinytg-core PUBLIC SDL3::SDL3 SDL3_image::SDL3_image-shared SDL3_ttf::SDL3_ttf ${QRENCODE_LIBRARY} PkgConfig::MEDIA)
if(UNIX)
    target_link_libraries(tinytg-core PUBLIC m)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    pkg_check_modules(LIBINPUT REQUIRED IMPORTED_TARGET libinput libudev)
    target_sources(tinytg-core PRIVATE src/direct_input.c)
    target_link_libraries(tinytg-core PUBLIC PkgConfig::LIBINPUT)
    target_compile_definitions(tinytg-core PUBLIC TINYTG_DIRECT_INPUT)
endif()

add_executable(tinytg-sdl src/main.c)
target_link_libraries(tinytg-sdl PRIVATE tinytg-core)

add_custom_command(TARGET tinytg-sdl POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fonts $<TARGET_FILE_DIR:tinytg-sdl>/fonts
)

set(TINYTG_WARNINGS -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tinytg-core PRIVATE ${TINYTG_WARNINGS})
    target_compile_options(tinytg-sdl PRIVATE ${TINYTG_WARNINGS})
endif()

if(TINYTG_TESTS)
    enable_testing()
    add_executable(tinytg-tests tests/logic_tests.c)
    target_link_libraries(tinytg-tests PRIVATE tinytg-core)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(tinytg-tests PRIVATE ${TINYTG_WARNINGS})
    endif()
    add_test(NAME tinytg-logic COMMAND tinytg-tests)
endif()
