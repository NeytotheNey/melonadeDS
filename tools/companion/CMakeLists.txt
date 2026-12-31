# The native tools for adding a GBA companion (docs/companions.md): companion-play runs a game without a window, companion-values prints what a companion reads.

cmake_minimum_required(VERSION 3.16)

project(companion-tools LANGUAGES C CXX)

if (MSVC)
    message(FATAL_ERROR "The companion tools need GCC. On Windows put MinGW's bin folder on the PATH and configure a new build folder with -G Ninja.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(APP_CPP "${REPO_ROOT}/app/src/main/cpp")

# Never built: it takes mGBA with the app's options and the list of the companions' files from the app's own GbaCore.cmake
include("${APP_CPP}/GbaCore.cmake")
add_library(app-gba-core STATIC EXCLUDE_FROM_ALL)
add_gba_core(app-gba-core PRIVATE)
get_target_property(COMPANION_SOURCES app-gba-core SOURCES)
# Without what needs the rest of the app, so a new companion's files are in by their lines there
list(FILTER COMPANION_SOURCES EXCLUDE REGEX "/(GbaCore|GbaAudioResampler|GbaWideView)\\.cpp$|/gbawide/")

add_library(miniz STATIC "${REPO_ROOT}/desktop/third_party/miniz/miniz.c")
target_include_directories(miniz SYSTEM PUBLIC "${REPO_ROOT}/desktop/third_party/miniz")

add_library(companion-game STATIC Files.cpp Game.cpp ${COMPANION_SOURCES})
target_include_directories(companion-game PUBLIC "${APP_CPP}" "${APP_CPP}/gamestate" "${REPO_ROOT}/melonDS-android-lib/src")
target_compile_options(companion-game PUBLIC -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
# With other definitions than mGBA's own, struct mCore has another layout
get_directory_property(MGBA_DIRECTORY_DEFINITIONS DIRECTORY "${APP_CPP}/mgba" COMPILE_DEFINITIONS)
get_target_property(MGBA_TARGET_DEFINITIONS mgba COMPILE_DEFINITIONS)
set_source_files_properties(Game.cpp PROPERTIES COMPILE_DEFINITIONS "${MGBA_DIRECTORY_DEFINITIONS};${MGBA_TARGET_DEFINITIONS}")
target_link_libraries(companion-game PUBLIC mgba miniz)

add_executable(companion-play play.cpp)
target_link_libraries(companion-play PRIVATE companion-game)

add_executable(companion-values values.cpp)
target_link_libraries(companion-values PRIVATE companion-game)

if (MINGW)
    target_link_options(companion-play PRIVATE -static)
    target_link_options(companion-values PRIVATE -static)
endif()
