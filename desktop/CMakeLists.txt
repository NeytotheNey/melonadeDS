# melonadeDS for PC: an SDL2 frontend around the same core and OpenGL/Compute renderers as the
# Android app, and the app's own native code (MelonInstance and the rest of melonade-shared,
# app/src/main/cpp/SharedNative.cmake). Built by desktop/build.sh with MSYS2 MinGW-w64 on Windows, or by desktop/build-linux.sh on Linux
# (see desktop/README.md).

cmake_minimum_required(VERSION 3.16)

project(melonade-desktop LANGUAGES C CXX)
if (WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

# no path of the PC that builds it in the binary: __FILE__ and debug info start at the repo's root (gcc on Windows takes / and \ as equal)
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX,ASM>:-ffile-prefix-map=${REPO_ROOT}=.>"
    "$<$<COMPILE_LANGUAGE:C,CXX,ASM>:-ffile-prefix-map=${CMAKE_BINARY_DIR}=./build>")

set(CORE_LIB "${CMAKE_CURRENT_SOURCE_DIR}/../melonDS-android-lib")
set(GL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/gl")

# The core includes MELONDS_GL_HEADER for its GL declarations: the GLES 3.2 headers with the
# functions loaded at run time (gl/pc_gl.h). Set before the core's subdirectory so it gets them too
include_directories("${GL_DIR}" "${GL_DIR}/khronos")
# (C and C++ only: windres runs its preprocessor through the shell, which takes the <> for redirections)
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-DMELONDS_GL_HEADER=<pc_gl.h$<ANGLE-R>>")

# what app/CMakeLists.txt sets for the core, plus the PC-only bits
set(BUILD_QT_SDL OFF CACHE BOOL "" FORCE)
set(ENABLE_GDBSTUB OFF CACHE BOOL "" FORCE)
set(ENABLE_OGLRENDERER ON CACHE BOOL "" FORCE)
# the Vulkan 3D renderer, with the headers in third_party as MSYS2 and distros may not have them
if (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(ENABLE_VKRENDERER ON CACHE BOOL "" FORCE)
    set(VULKAN_HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan-headers")
else()
    set(ENABLE_VKRENDERER OFF CACHE BOOL "" FORCE)
endif()
# LTO through MinGW's ld is slow and gains little for a test build
set(ENABLE_LTO_RELEASE OFF CACHE BOOL "" FORCE)
add_subdirectory("${CORE_LIB}" "${CMAKE_BINARY_DIR}/melonDS-android-lib")

# the core's net code (MelonInstance's Net), with the app's enet, as app/CMakeLists.txt adds them
set(APP_CPP "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/cpp")
add_subdirectory("${APP_CPP}/enet" "${CMAKE_BINARY_DIR}/enet")
target_include_directories(enet INTERFACE "${APP_CPP}/enet/include")
list(APPEND CMAKE_MODULE_PATH "${CORE_LIB}/cmake")
add_subdirectory("${CORE_LIB}/src/net" "${CMAKE_BINARY_DIR}/net-utils")

# the app's shared native code: its <GLES3/gl3.h> is pc_gl.h here (gl/shim)
include("${APP_CPP}/SharedNative.cmake")
target_include_directories(melonade-shared PRIVATE "${GL_DIR}/shim")

find_package(SDL2 REQUIRED)

# Dear ImGui (third_party/imgui, a tagged release) with its SDL2 and OpenGL3 backends, the latter on its GLES 3 path: the shaders are GLSL ES,
# whose functions it calls through pc_gl.h (gl/shim/GLES3/gl3.h), the same pointers as the core
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
# (without them in imgui-core, which the tests run without a window)
add_library(imgui-core STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp)
target_include_directories(imgui-core PUBLIC "${IMGUI_DIR}")
target_compile_definitions(imgui-core PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
add_library(imgui STATIC
    ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PRIVATE "${GL_DIR}/shim")
target_compile_definitions(imgui PRIVATE IMGUI_IMPL_OPENGL_ES3)
target_link_libraries(imgui PUBLIC imgui-core PRIVATE SDL2::SDL2)

# the game library's vendored C libraries (third_party/README.md): SQLite for library.db, miniz for zip files, the LZMA SDK's 7z decoder
# (stb_image, for the downloaded art, is a header that src/ArtImage.cpp builds)
set(THIRD_PARTY "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
add_library(sqlite3 STATIC "${THIRD_PARTY}/sqlite/sqlite3.c")
# no extensions loaded from DLLs; double-quoted strings are identifiers only (SQLite's advice for new code)
target_compile_definitions(sqlite3 PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_THREADSAFE=1 SQLITE_DEFAULT_MEMSTATUS=0)
add_library(miniz STATIC "${THIRD_PARTY}/miniz/miniz.c")
# nanosvg (header-only) for the layouts' SVG backgrounds, built in src/render/NanoSvg.c
add_library(nanosvg STATIC src/render/NanoSvg.c)
target_include_directories(nanosvg PRIVATE "${THIRD_PARTY}")
add_library(lzma7z STATIC
    "${THIRD_PARTY}/lzma/7zAlloc.c" "${THIRD_PARTY}/lzma/7zArcIn.c" "${THIRD_PARTY}/lzma/7zBuf.c" "${THIRD_PARTY}/lzma/7zBuf2.c"
    "${THIRD_PARTY}/lzma/7zCrc.c" "${THIRD_PARTY}/lzma/7zCrcOpt.c" "${THIRD_PARTY}/lzma/7zDec.c" "${THIRD_PARTY}/lzma/7zFile.c"
    "${THIRD_PARTY}/lzma/7zStream.c" "${THIRD_PARTY}/lzma/Bcj2.c" "${THIRD_PARTY}/lzma/Bra.c" "${THIRD_PARTY}/lzma/Bra86.c"
    "${THIRD_PARTY}/lzma/BraIA64.c" "${THIRD_PARTY}/lzma/CpuArch.c" "${THIRD_PARTY}/lzma/Delta.c" "${THIRD_PARTY}/lzma/Lzma2Dec.c"
    "${THIRD_PARTY}/lzma/LzmaDec.c" "${THIRD_PARTY}/lzma/Ppmd7.c" "${THIRD_PARTY}/lzma/Ppmd7Dec.c")
# as the SDK's own 7z decoder sample builds it (C/Util/7z/makefile.gcc)
target_compile_definitions(lzma7z PRIVATE Z7_PPMD_SUPPORT Z7_EXTRACT_ONLY)

# rcheevos' ROM hashes (rc_hash, the Nintendo DS method the library uses), which the app's rcheevos target leaves out: hash.c and
# hash_rom.c from the same vendored copy, without the disc, zip and encrypted hashers they'd need the rest of rhash for
set(RCHEEVOS_DIR "${APP_CPP}/rcheevos")
add_library(rhash-rom STATIC "${RCHEEVOS_DIR}/src/rhash/hash.c" "${RCHEEVOS_DIR}/src/rhash/hash_rom.c")
target_include_directories(rhash-rom PRIVATE "${RCHEEVOS_DIR}/include" "${RCHEEVOS_DIR}/src")
target_compile_definitions(rhash-rom PRIVATE RC_DISABLE_LUA=1 RC_HASH_NO_DISC RC_HASH_NO_ZIP RC_HASH_NO_ENCRYPTED)
# md5, rc_path_* and the rest it calls are in rcheevos
target_link_libraries(rhash-rom PRIVATE rcheevos)

# rcheevos' server API (rapi: the requests and replies), which rc_client (src/achievements, in the app's rcheevos target already) calls
# and the app's target leaves out; desktop only. rc_client.c calls into it and it calls rcheevos' rc_buffer and JSON helpers back, so each
# links the other and CMake repeats them on the link line
add_library(rcheevos-rapi STATIC
    "${RCHEEVOS_DIR}/src/rapi/rc_api_common.c"
    "${RCHEEVOS_DIR}/src/rapi/rc_api_editor.c"
    "${RCHEEVOS_DIR}/src/rapi/rc_api_info.c"
    "${RCHEEVOS_DIR}/src/rapi/rc_api_runtime.c"
    "${RCHEEVOS_DIR}/src/rapi/rc_api_user.c")
target_include_directories(rcheevos-rapi PRIVATE "${RCHEEVOS_DIR}/include" "${RCHEEVOS_DIR}/src")
target_compile_definitions(rcheevos-rapi PRIVATE RC_DISABLE_LUA=1)
target_link_libraries(rcheevos-rapi PRIVATE rcheevos)
target_link_libraries(rcheevos INTERFACE rcheevos-rapi)

add_executable(melonade-desktop
    src/main.cpp
    src/BuiltInMotion.cpp
    src/BuiltInMotion.h
    src/achievements/Achievements.cpp
    src/achievements/Achievements.h
    src/achievements/AchievementsLogic.cpp
    src/achievements/AchievementsLogic.h
    src/achievements/BadgeCache.cpp
    src/achievements/BadgeCache.h
    src/ArtImage.cpp
    src/ArtImage.h
    src/Audio.cpp
    src/Audio.h
    src/camera/GbaExpand.cpp
    src/camera/GbaExpand.h
    src/camera/LookBand.cpp
    src/camera/LookBand.h
    src/camera/LuaWideCameraRequests.cpp
    src/camera/LuaWideCameraRequests.h
    src/camera/WideCamera.cpp
    src/camera/WideCamera.h
    src/camera/WideCameraController.cpp
    src/camera/WideCameraController.h
    src/camera/WidescreenLaunch.cpp
    src/camera/WidescreenLaunch.h
    src/cheats/CheatBindings.cpp
    src/cheats/CheatBindings.h
    src/cheats/CheatCode.cpp
    src/cheats/CheatCode.h
    src/cheats/CheatDb.cpp
    src/cheats/CheatDb.h
    src/cheats/CheatModel.h
    src/cheats/CheatParsers.h
    src/cheats/Cheats.cpp
    src/cheats/Cheats.h
    src/cheats/CheatText.cpp
    src/cheats/CheatText.h
    src/cheats/GbaCheats.cpp
    src/cheats/GbaCheats.h
    src/cheats/SessionCheats.cpp
    src/cheats/SessionCheats.h
    src/cheats/UsrCheatParser.cpp
    src/cheats/XmlCheatParser.cpp
    src/cheats/XmlReader.cpp
    src/cheats/XmlReader.h
    src/CommandLine.cpp
    src/CommandLine.h
    src/Controls.cpp
    src/Controls.h
    src/CoreSettings.cpp
    src/CoreSettings.h
    src/DebugDumps.cpp
    src/DebugDumps.h
    src/DesktopEventMessenger.cpp
    src/DesktopEventMessenger.h
    src/DesktopLog.cpp
    src/DesktopPlatform.cpp
    src/EmulatorThread.cpp
    src/EmulatorThread.h
    src/FileBrowser.cpp
    src/FileBrowser.h
    src/FileDialog.cpp
    src/FileDialog.h
    src/FileUtil.cpp
    src/FileUtil.h
    src/FirmwareProfile.cpp
    src/FirmwareProfile.h
    src/FirmwareStore.cpp
    src/FirmwareStore.h
    src/Gamescope.h
    src/GameSession.cpp
    src/GameSession.h
    src/GLProfile.cpp
    src/GLProfile.h
    src/HostBindings.cpp
    src/HostBindings.h
    src/Http.cpp
    src/Http.h
    src/ImageFile.cpp
    src/ImageFile.h
    src/Input.cpp
    src/Input.h
    src/InputBindings.cpp
    src/InputBindings.h
    src/InputCapture.cpp
    src/InputInternal.h
    src/InputLabels.cpp
    src/InputProfiles.cpp
    src/InputSets.cpp
    src/KeyTaken.cpp
    src/KeyTaken.h
    src/layout/LayoutEditing.cpp
    src/layout/LayoutEditing.h
    src/layout/LayoutEditSession.cpp
    src/layout/LayoutEditSession.h
    src/layout/LayoutGeometry.cpp
    src/layout/LayoutGeometry.h
    src/layout/LayoutModel.cpp
    src/layout/LayoutModel.h
    src/layout/Layouts.cpp
    src/layout/Layouts.h
    src/LanRun.cpp
    src/LanRun.h
    src/Library.cpp
    src/Library.h
    src/LibraryDb.cpp
    src/LibraryDb.h
    src/lua/LuaSession.cpp
    src/lua/LuaSession.h
    src/lua/requests/LuaEffectRequests.h
    src/lua/requests/LuaLayoutRequests.cpp
    src/lua/requests/LuaLayoutRequests.h
    src/lua/requests/LuaUiOverrides.cpp
    src/lua/requests/LuaUiOverrides.h
    src/Metadata.h
    src/MetadataArtRules.cpp
    src/MetadataArtRules.h
    src/MetadataLibretro.cpp
    src/MetadataRa.cpp
    src/MetadataSync.cpp
    src/MetadataSync.h
    src/MetadataSyncInternal.h
    src/Multiplayer.cpp
    src/Multiplayer.h
    src/NetSetup.cpp
    src/NetSetup.h
    src/overlay/FrameIntervals.cpp
    src/overlay/FrameIntervals.h
    src/overlay/GpuEngines.cpp
    src/overlay/GpuEngines.h
    src/overlay/OverlayText.cpp
    src/overlay/OverlayText.h
    src/overlay/PerformanceSampler.cpp
    src/overlay/PerformanceSampler.h
    src/overlay/SysfsText.cpp
    src/overlay/SysfsText.h
    src/overlay/SystemSources.cpp
    src/overlay/SystemSources.h
    src/MicDevices.cpp
    src/MicDevices.h
    src/MicInput.cpp
    src/MicInput.h
    src/MicRing.cpp
    src/MicRing.h
    src/MotionInput.cpp
    src/MotionInput.h
    src/MotionSample.h
    src/PlatformBase.cpp
    src/Frontend.h
    src/PlayTime.cpp
    src/PlayTime.h
    src/Presenter.cpp
    src/Presenter.h
    src/PresenterPlace.cpp
    src/render/Backgrounds.cpp
    src/render/BackgroundBuild.h
    src/render/Backgrounds.h
    src/render/BloomEffect.cpp
    src/render/BloomEffect.h
    "${CMAKE_BINARY_DIR}/generated/background_files.inc"
    src/render/Comp1xExpander.cpp
    src/render/Comp1xExpander.h
    src/render/DebandFold.h
    src/render/DepthOfFieldEffect.cpp
    src/render/DepthOfFieldEffect.h
    src/render/EffectBuildThread.cpp
    src/render/EffectBuildThread.h
    src/render/EffectChoice.cpp
    src/render/EffectChoice.h
    src/render/EffectPrograms.cpp
    src/render/EffectPrograms.h
    src/render/FrameTextureLayout.h
    src/render/PassChain.cpp
    src/render/PassChain.h
    src/render/PassRegions.cpp
    src/render/PassRegions.h
    src/render/PrePass.cpp
    src/render/PrePass.h
    src/render/PresentFrame.h
    src/render/Shader.cpp
    src/render/Shader.h
    src/render/ShadeEffect.cpp
    src/render/ShadeEffect.h
    src/render/ShaderLibrary.cpp
    src/render/ShaderLibrary.h
    src/render/VideoFilterPipeline.cpp
    src/render/VideoFilterPipeline.h
    src/render/ScreenRenderer.cpp
    src/render/ScreenRenderer.h
    src/render/SunEffect.cpp
    src/render/SunEffect.h
    src/render/SvgBackground.cpp
    src/render/SvgBackground.h
    src/render/TiltShiftEffect.h
    "${CMAKE_BINARY_DIR}/generated/shader_files.inc"
    src/Resources.h
    src/RewindSettings.cpp
    src/RewindSettings.h
    src/RewindStates.cpp
    src/RewindStates.h
    src/RomFile.cpp
    src/RomFile.h
    src/RomHashes.cpp
    src/RomConfig.cpp
    src/RomConfig.h
    src/RunConfig.cpp
    src/RunConfig.h
    src/RunOptions.h
    src/SaveBackupNames.cpp
    src/SaveBackupNames.h
    src/SaveBackups.cpp
    src/SaveBackups.h
    src/SaveFile.cpp
    src/SaveBindings.cpp
    src/SaveBindings.h
    src/SaveClash.cpp
    src/SaveClash.h
    src/SaveSlots.cpp
    src/SaveSlots.h
    src/ScreenWindows.cpp
    src/ScreenWindows.h
    src/Secret.cpp
    src/Secret.h
    src/Settings.cpp
    src/Settings.h
    src/SleepHold.h
    src/DisplayLoss.cpp
    src/DisplayLoss.h
    src/SleepWatch.cpp
    src/SleepWatch.h
    src/StateFiles.cpp
    src/StateFiles.h
    src/SystemBindings.cpp
    src/SystemBindings.h
    src/UiScript.cpp
    src/UiScript.h
    src/UiScriptRunner.cpp
    src/UiScriptRunner.h
    src/VsyncSource.cpp
    src/VsyncSource.h
    src/WindowPlaces.cpp
    src/WindowPlaces.h
    src/ui/AchievementsScreen.cpp
    src/ui/ControlsInternal.h
    src/ui/CoverBackdrop.cpp
    src/ui/CoverBackdrop.h
    src/ui/Crest.cpp
    src/ui/Crest.h
    src/ui/CrestPattern.cpp
    src/ui/CrestPattern.h
    src/ui/DragGesture.cpp
    src/ui/DragGesture.h
    src/ui/DragScroll.cpp
    src/ui/DragScroll.h
    src/ui/FileBrowserScreen.cpp
    src/ui/FirmwareScreen.cpp
    src/ui/FocusReturn.cpp
    src/ui/FocusReturn.h
    src/ui/Fonts.cpp
    src/ui/Fonts.h
    src/ui/FrozenFrame.cpp
    src/ui/FrozenFrame.h
    src/ui/GameDetailsScreen.cpp
    src/ui/GameSettingsScreen.cpp
    src/ui/GameTint.cpp
    src/ui/GameTint.h
    src/ui/Host.h
    src/ui/Icons.h
    src/ui/InputScreen.cpp
    src/ui/Keyboard.cpp
    src/ui/KeyboardTestScreen.cpp
    src/ui/KeyProfilesScreen.cpp
    src/ui/LaunchCard.cpp
    src/ui/LaunchCard.h
    src/ui/LaunchCardLayout.cpp
    src/ui/LaunchCardLayout.h
    src/ui/LayoutEditor.h
    src/ui/LayoutEditorMenus.cpp
    src/ui/LayoutEditorScreen.cpp
    src/ui/LayoutsScreen.cpp
    src/ui/CheatFormScreen.cpp
    src/ui/CheatImportScreen.cpp
    src/ui/CheatScreens.h
    src/ui/CheatsScreen.cpp
    src/ui/LibraryArt.cpp
    src/ui/LibraryCards.cpp
    src/ui/LibraryCards.h
    src/ui/LibraryLayout.cpp
    src/ui/LibraryLayout.h
    src/ui/LibraryList.cpp
    src/ui/LibraryPanels.cpp
    src/ui/LibraryScreen.cpp
    src/ui/LibraryScreen.h
    src/ui/LibrarySide.cpp
    src/ui/LibraryText.cpp
    src/ui/LibraryText.h
    src/ui/LineIcon.cpp
    src/ui/LineIcon.h
    src/ui/LuaOptionControls.cpp
    src/ui/LuaOptionControls.h
    src/ui/ModsScreen.cpp
    src/ui/MultiplayerScreen.cpp
    src/ui/PanelScreen.cpp
    src/ui/PauseLayout.cpp
    src/ui/PauseLayout.h
    src/ui/PauseMenu.h
    src/ui/PauseScreen.cpp
    src/ui/PerformanceOverlay.cpp
    src/ui/PerformanceOverlay.h
    src/ui/PerformanceOverlayScreen.cpp
    src/ui/PointerDrag.cpp
    src/ui/PointerDrag.h
    src/ui/RaOverlay.cpp
    src/ui/RaOverlay.h
    src/ui/RewindScreen.cpp
    src/ui/SaveBackupsScreen.cpp
    src/ui/Screen.h
    src/ui/Screens.h
    src/ui/ScreenStack.cpp
    src/ui/ScreenStack.h
    src/ui/SettingsPages.cpp
    src/ui/SettingsPages.h
    src/ui/SettingsPreview.cpp
    src/ui/SettingsPreview.h
    src/ui/SettingsRows.cpp
    src/ui/SettingsRows.h
    src/ui/SettingsScreen.cpp
    src/ui/SideName.cpp
    src/ui/SideName.h
    src/ui/StatesScreen.cpp
    src/ui/Terminal.cpp
    src/ui/Terminal.h
    src/ui/TerminalColors.cpp
    src/ui/TerminalColors.h
    src/ui/TerminalControls.cpp
    src/ui/TerminalMath.cpp
    src/ui/TerminalMath.h
    src/ui/Theme.cpp
    src/ui/Theme.h
    src/ui/Ui.cpp
    src/ui/Ui.h
    src/ui/UiTextures.cpp
    src/ui/Widgets.cpp
    src/ui/Widgets.h
    gl/pc_gl_loader.cpp
    gl/pc_gl.h)

# the app's version (versionName and versionCode in buildSrc/src/main/kotlin/AppConfig.kt, the Gradle config), for the exe's version info
# and --help: generated/version.h
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../buildSrc/src/main/kotlin/AppConfig.kt" APP_CONFIG)
string(REGEX MATCH "versionName = \"([0-9.]+)\"" _match "${APP_CONFIG}")
set(MELONADE_VERSION_NAME "${CMAKE_MATCH_1}")
string(REGEX MATCH "versionCode = ([0-9]+)" _match "${APP_CONFIG}")
set(MELONADE_VERSION_CODE "${CMAKE_MATCH_1}")
if (NOT MELONADE_VERSION_NAME OR NOT MELONADE_VERSION_CODE)
    message(FATAL_ERROR "can't read versionName and versionCode from AppConfig.kt")
endif()
string(REPLACE "." "," MELONADE_VERSION_COMMAS "${MELONADE_VERSION_NAME}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../buildSrc/src/main/kotlin/AppConfig.kt")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/version.h" CONTENT
"// generated by CMakeLists.txt from AppConfig.kt
#pragma once
#define MELONADE_VERSION_NAME \"${MELONADE_VERSION_NAME}\"
#define MELONADE_VERSION_COMMAS ${MELONADE_VERSION_COMMAS},${MELONADE_VERSION_CODE}
")
message(STATUS "melonadeDS ${MELONADE_VERSION_NAME} (${MELONADE_VERSION_CODE})")

# the app's shaders as desktop/shaders has them (exported from the app's opengl/shaders/*.kt by DesktopShaderExportTest, README.md), embedded so the
# exe needs no files next to it: generated/shader_files.inc, made again when a file there changes
file(GLOB SHADER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shaders.json")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/generated/shader_files.inc"
    COMMAND ${CMAKE_COMMAND} "-DSHADER_DIR=${CMAKE_CURRENT_SOURCE_DIR}/shaders" "-DOUTPUT=${CMAKE_BINARY_DIR}/generated/shader_files.inc"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/EmbedShaders.cmake"
    DEPENDS ${SHADER_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/EmbedShaders.cmake"
    COMMENT "Embedding desktop/shaders")

# the app's built-in backgrounds (its assets' SVGs), embedded the same way, so the exe shows them with no files next to it:
# generated/background_files.inc
set(BACKGROUND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/assets/backgrounds")
file(GLOB BACKGROUND_SOURCES CONFIGURE_DEPENDS "${BACKGROUND_DIR}/*.svg")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/generated/background_files.inc"
    COMMAND ${CMAKE_COMMAND} "-DBACKGROUND_DIR=${BACKGROUND_DIR}" "-DOUTPUT=${CMAKE_BINARY_DIR}/generated/background_files.inc"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/EmbedBackgrounds.cmake"
    DEPENDS ${BACKGROUND_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/EmbedBackgrounds.cmake"
    COMMENT "Embedding the app's backgrounds")

# the resource script embeds these, so it's compiled again when one changes
set_source_files_properties(src/resources.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app.ico;${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest;${CMAKE_BINARY_DIR}/generated/version.h;${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/roboto/Roboto-Regular.ttf;${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/roboto/Roboto-Medium.ttf;${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/material-symbols/MaterialSymbolsOutlined-subset.ttf;${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/jersey10/Jersey10-Regular.ttf;${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf")

if (WIN32)
    target_sources(melonade-desktop PRIVATE src/overlay/WindowsGpu.cpp src/overlay/WindowsGpu.h src/resources.rc)
else()
    # Linux has no resources in the executable: the menus' fonts and the controller mappings are files, found in the install's
    # share/melonadeDS/ (the rules below) and else in third_party/, the path compiled in here (FindDataFile, Settings.cpp)
    set_source_files_properties(src/Settings.cpp PROPERTIES COMPILE_DEFINITIONS "MELONADE_THIRD_PARTY_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/third_party\"")
    # cmake --install --component melonade (build-linux.sh --install): the binary in bin/, its data in share/melonadeDS/ (each file
    # with its license), the icon and the menu entry; the component leaves out enet's own rules (its library and headers)
    install(TARGETS melonade-desktop RUNTIME DESTINATION bin COMPONENT melonade)
    install(FILES third_party/gamecontrollerdb/gamecontrollerdb.txt DESTINATION share/melonadeDS COMPONENT melonade)
    install(FILES third_party/fonts/roboto/Roboto-Regular.ttf third_party/fonts/roboto/Roboto-Medium.ttf third_party/fonts/roboto/OFL.txt
        DESTINATION share/melonadeDS/fonts/roboto COMPONENT melonade)
    install(FILES third_party/fonts/material-symbols/MaterialSymbolsOutlined-subset.ttf third_party/fonts/material-symbols/LICENSE
        DESTINATION share/melonadeDS/fonts/material-symbols COMPONENT melonade)
    install(FILES third_party/fonts/jersey10/Jersey10-Regular.ttf third_party/fonts/jersey10/OFL.txt
        DESTINATION share/melonadeDS/fonts/jersey10 COMPONENT melonade)
    install(FILES third_party/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf third_party/fonts/jetbrains-mono/OFL.txt
        DESTINATION share/melonadeDS/fonts/jetbrains-mono COMPONENT melonade)
    install(FILES third_party/gamecontrollerdb/LICENSE DESTINATION share/melonadeDS RENAME gamecontrollerdb-LICENSE COMPONENT melonade)
    # src/app.png is app.ico's 256 x 256 image
    install(FILES src/app.png DESTINATION share/icons/hicolor/256x256/apps RENAME melonade-desktop.png COMPONENT melonade)
    # the menu entry with Exec= the installed binary's full path, which only the install knows (its --prefix)
    install(CODE "set(MELONADE_DESKTOP_ENTRY \"${CMAKE_CURRENT_SOURCE_DIR}/src/melonade-desktop.desktop\")
        set(MELONADE_DESKTOP_ENTRY_TEMP \"${CMAKE_CURRENT_BINARY_DIR}/desktop-entry\")
        include(\"${CMAKE_CURRENT_SOURCE_DIR}/InstallDesktopEntry.cmake\")" COMPONENT melonade)
endif()

# third_party/: vendored libraries (third_party/README.md)
target_include_directories(melonade-desktop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CORE_LIB}/src" "${GL_DIR}/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party" "${CMAKE_BINARY_DIR}/generated")
# Windows 10 APIs (SetProcessInformation for power throttling)
if (WIN32)
    target_compile_definitions(melonade-desktop PRIVATE _WIN32_WINNT=0x0A00)
endif()
# our own code builds with these warnings, and changes add none (docs/coding-standards.md, rule 7)
target_compile_options(melonade-desktop PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
# ole32/uuid: COM for the file dialog (shell32) and the slot screenshots (windowscodecs, WIC); winhttp for the metadata sync's requests,
# bcrypt for the ROMs' MD5 and SHA1, crypt32 for the Web API key (DPAPI), dxgi for the monitor's vsyncs (frame pacing), pdh for the graphics
# card's load and memory (the performance overlay); all system DLLs
# rhash-rom before melonade-shared, whose rcheevos it calls into
target_link_libraries(melonade-desktop PRIVATE rhash-rom melonade-shared core imgui sqlite3 miniz lzma7z nanosvg)
if (WIN32)
    target_link_libraries(melonade-desktop PRIVATE SDL2::SDL2main SDL2::SDL2 winmm ole32 uuid shell32 windowscodecs winhttp bcrypt crypt32 dxgi pdh)
else()
    # OpenSSL's libcrypto for the hashes bcrypt makes on Windows; through pkg-config, the system libraries for what Windows has built
    # in: libcurl for HTTP (WinHTTP), libsecret for the saved secrets (DPAPI), fontconfig for the CJK fonts (the Windows font folder),
    # libwebp and libwebpdemux (animated WebP) for WebP art (WIC), libdrm for the display's vblanks (DXGI)
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
    pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
    pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
    pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp libwebpdemux)
    # sd-bus (libsystemd) for the desktop portal (the file dialog, the dark mode and the trash) and logind's sleep signal
    pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
    pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
    target_sources(melonade-desktop PRIVATE src/Portal.cpp src/Portal.h)
    target_link_libraries(melonade-desktop PRIVATE SDL2::SDL2 OpenSSL::Crypto PkgConfig::CURL PkgConfig::LIBSECRET PkgConfig::FONTCONFIG
        PkgConfig::WEBP PkgConfig::SYSTEMD PkgConfig::DRM)
endif()

if (MINGW)
    # a GUI program (no console window of its own; a run from a console writes to it, see AttachParentConsole in main.cpp); static so the
    # exe only needs SDL2.dll next to it
    target_link_options(melonade-desktop PRIVATE -static-libgcc -static-libstdc++ -mwindows)
    # winpthread, which libstdc++ needs, statically too, or the exe won't start without MSYS2; not all of it, as it has version info of its own
    target_link_libraries(melonade-desktop PRIVATE -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic)
    # SDL2.dll next to the exes so they run outside the MSYS2 shell, copied by one target so that two don't write it at once
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/SDL2.dll"
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:SDL2::SDL2> "${CMAKE_CURRENT_BINARY_DIR}/SDL2.dll"
        DEPENDS $<TARGET_FILE:SDL2::SDL2>)
    add_custom_target(sdl2-dll DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/SDL2.dll")
    add_dependencies(melonade-desktop sdl2-dll)
    # the controller mappings (third_party/gamecontrollerdb)
    add_custom_command(TARGET melonade-desktop POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/third_party/gamecontrollerdb/gamecontrollerdb.txt"
            $<TARGET_FILE_DIR:melonade-desktop>)
endif()

# GBA games, after every other library, as in app/CMakeLists.txt
include("${APP_CPP}/GbaCore.cmake")
add_gba_core(melonade-desktop PRIVATE)

# melonade-desktop-tests: the desktop's pure logic (the WideMelon camera and the layout geometry) with the app's Kotlin tests ported, built
# from those sources alone (no window, GL or core); desktop/build.sh builds and runs it (README.md, Tests)
add_executable(melonade-desktop-tests
    tests/Test.h
    tests/TestMain.cpp
    tests/GbaExpandTests.cpp
    tests/LookAroundTests.cpp
    tests/LuaBloomRequestsTests.cpp
    tests/LuaDepthOfFieldRequestsTests.cpp
    tests/LuaLayoutRequestsTests.cpp
    tests/LuaShadeRequestsTests.cpp
    tests/LuaSunRequestsTests.cpp
    tests/LuaTiltShiftRequestsTests.cpp
    tests/LuaUiOverridesTests.cpp
    tests/LuaWideCameraRequestsTests.cpp
    tests/ScreensDrawingTests.cpp
    tests/WideCameraControllerTests.cpp
    tests/WideCameraTests.cpp
    tests/WidescreenLaunchTests.cpp
    src/camera/GbaExpand.cpp
    src/camera/GbaExpand.h
    src/camera/LookBand.cpp
    src/camera/LookBand.h
    src/camera/LuaWideCameraRequests.cpp
    src/camera/LuaWideCameraRequests.h
    src/camera/WideCamera.cpp
    src/camera/WideCamera.h
    src/camera/WideCameraController.cpp
    src/camera/WideCameraController.h
    src/camera/WidescreenLaunch.cpp
    src/camera/WidescreenLaunch.h
    src/layout/LayoutEditing.cpp
    src/layout/LayoutEditing.h
    src/layout/LayoutGeometry.cpp
    src/layout/LayoutGeometry.h
    src/layout/LayoutModel.cpp
    src/layout/LayoutModel.h)
# the scripts' arbiters (src/lua/requests); the effects' values are render/PresentFrame.h's, whose core and GL headers are only declarations
target_sources(melonade-desktop-tests PRIVATE
    src/lua/requests/LuaEffectRequests.h
    src/lua/requests/LuaLayoutRequests.cpp
    src/lua/requests/LuaLayoutRequests.h
    src/lua/requests/LuaUiOverrides.cpp
    src/lua/requests/LuaUiOverrides.h)
# the scripts' folder, headers, options and saved data (src/lua, the app's Kotlin side of the Lua mods), in the exe and tested here; the
# saved data's file names hash with bcrypt's SHA-256
set(LUA_SCRIPT_SOURCES
    src/lua/LuaScriptDataStore.cpp
    src/lua/LuaScriptDataStore.h
    src/lua/LuaScriptFolderContent.cpp
    src/lua/LuaScriptFolderContent.h
    src/lua/LuaScriptFolderSync.cpp
    src/lua/LuaScriptFolderSync.h
    src/lua/LuaScriptHeaderParser.cpp
    src/lua/LuaScriptHeaderParser.h
    src/lua/LuaScriptOption.cpp
    src/lua/LuaScriptOption.h
    src/lua/LuaScriptStorage.cpp
    src/lua/LuaScriptStorage.h
    src/lua/LuaText.cpp
    src/lua/LuaText.h)
target_sources(melonade-desktop PRIVATE ${LUA_SCRIPT_SOURCES})
target_sources(melonade-desktop-tests PRIVATE ${LUA_SCRIPT_SOURCES}
    tests/LuaScriptDataStoreTests.cpp
    tests/LuaScriptFolderContentTests.cpp
    tests/LuaScriptFolderSyncTests.cpp
    tests/LuaScriptHeaderParserTests.cpp
    tests/LuaScriptOptionTests.cpp
    tests/LuaScriptTestText.h
    tests/RomConfigTests.cpp
    src/RomConfig.cpp
    src/RomConfig.h)
# where the presenter puts the screens (Presenter::Place), a frame's texture coordinates and the effects' regions and programs, with the GL headers only
target_sources(melonade-desktop-tests PRIVATE
    tests/BackgroundBuildTests.cpp
    tests/DebandFoldTests.cpp
    tests/EffectChoiceTests.cpp
    tests/EffectProgramsTests.cpp
    tests/OneScreenTests.cpp
    tests/PassRegionsTests.cpp
    src/PresenterPlace.cpp
    src/render/BackgroundBuild.h
    src/render/DebandFold.h
    src/render/EffectChoice.cpp
    src/render/EffectChoice.h
    src/render/EffectPrograms.cpp
    src/render/EffectPrograms.h
    src/render/FrameTextureLayout.h
    src/render/PassRegions.cpp
    src/render/PassRegions.h)
# a game's crest, tint and blurred cover (src/ui), without what draws them
target_sources(melonade-desktop-tests PRIVATE
    tests/CoverBackdropTests.cpp
    tests/CrestPatternTests.cpp
    tests/GameTintTests.cpp
    src/ui/CoverBackdrop.cpp
    src/ui/CoverBackdrop.h
    src/ui/CrestPattern.cpp
    src/ui/CrestPattern.h
    src/ui/GameTint.cpp
    src/ui/GameTint.h)
# the library's layout and texts (src/ui/LibraryLayout, LibraryText), which need no ImGui
target_sources(melonade-desktop-tests PRIVATE
    tests/LibraryLayoutTests.cpp
    tests/LibraryTextTests.cpp
    src/ui/LibraryLayout.cpp
    src/ui/LibraryLayout.h
    src/ui/LibraryText.cpp
    src/ui/LibraryText.h)
# the RetroAchievements client's pure parts (src/achievements/AchievementsLogic), which only need rc_client.h's types
target_sources(melonade-desktop-tests PRIVATE
    tests/AchievementsLogicTests.cpp
    src/achievements/AchievementsLogic.cpp
    src/achievements/AchievementsLogic.h)
# the Terminal look's colors, sizes, presses and motion, and the menus' keys, which need only ImGui's and SDL's headers
target_sources(melonade-desktop-tests PRIVATE
    tests/DragGestureTests.cpp
    tests/TerminalLookTests.cpp
    src/ui/DragGesture.cpp
    src/ui/DragGesture.h
    src/ui/TerminalColors.cpp
    src/ui/TerminalColors.h
    src/ui/TerminalMath.cpp
    src/ui/TerminalMath.h
    src/ui/Theme.h
    src/Controls.cpp
    src/Controls.h)
target_include_directories(melonade-desktop-tests PRIVATE "${IMGUI_DIR}" $<TARGET_PROPERTY:SDL2::SDL2,INTERFACE_INCLUDE_DIRECTORIES>)
# the menus' dragging and focus on a real ImGui context, fed with events and without a window
target_sources(melonade-desktop-tests PRIVATE
    tests/MenuInputTests.cpp
    src/ui/DragScroll.cpp
    src/ui/DragScroll.h
    src/ui/FocusReturn.cpp
    src/ui/FocusReturn.h
    src/ui/PointerDrag.cpp
    src/ui/PointerDrag.h)
target_link_libraries(melonade-desktop-tests PRIVATE imgui-core)
# the settings' pages, their places and their icons (src/ui/SettingsPages, LineIcon)
target_sources(melonade-desktop-tests PRIVATE
    tests/LineIconTests.cpp
    tests/SettingsPagesTests.cpp
    src/ui/LineIcon.cpp
    src/ui/LineIcon.h
    src/ui/SettingsPages.cpp
    src/ui/SettingsPages.h)
# the menus' plain parts (src/ui): the launch card's way, the pause menu's places and which screens are in sight, the same way
target_sources(melonade-desktop-tests PRIVATE
    tests/LaunchCardLayoutTests.cpp
    tests/PauseLayoutTests.cpp
    src/ui/LaunchCardLayout.cpp
    src/ui/LaunchCardLayout.h
    tests/ScreenStackTests.cpp
    src/ui/ScreenStack.cpp
    src/ui/ScreenStack.h
    src/ui/PauseLayout.cpp
    src/ui/PauseLayout.h)
# the rewind settings and the rewind window's row (src/RewindSettings), plain logic, and the shared code's states
target_sources(melonade-desktop-tests PRIVATE
    tests/RewindManagerTests.cpp
    tests/RewindSettingsTests.cpp
    "${APP_CPP}/RewindManager.cpp"
    src/RewindSettings.cpp
    src/RewindSettings.h)
# the app's settings for the core (src/CoreSettings), over Settings, which each platform's own part below links
target_sources(melonade-desktop-tests PRIVATE
    tests/CoreSettingsTests.cpp
    src/CoreSettings.cpp
    src/CoreSettings.h)
# the microphone (src/MicInput) with a made-up device
target_sources(melonade-desktop-tests PRIVATE
    tests/MicInputTests.cpp
    src/MicInput.cpp
    src/MicInput.h
    src/MicRing.cpp
    src/MicRing.h)
# which keys the player's bindings take from the fixed hotkeys (src/KeyTaken), with SDL's headers only
target_sources(melonade-desktop-tests PRIVATE
    tests/KeyTakenTests.cpp
    src/KeyTaken.cpp
    src/KeyTaken.h)
# the input mapping and its profiles (src/Input), fed with SDL's events and without a window or a controller
target_sources(melonade-desktop-tests PRIVATE
    tests/InputSetsTests.cpp
    src/Input.cpp
    src/InputCapture.cpp
    src/InputLabels.cpp
    src/InputProfiles.cpp
    src/InputSets.cpp
    src/layout/Layouts.cpp
    src/layout/Layouts.h)
target_link_libraries(melonade-desktop-tests PRIVATE SDL2::SDL2)
if (MINGW)
    add_dependencies(melonade-desktop-tests sdl2-dll)
endif()
# the Motion Pak's axes and the computer's own sensor (src/BuiltInMotion), with files in place of /sys
target_sources(melonade-desktop-tests PRIVATE
    tests/MotionTests.cpp
    src/BuiltInMotion.cpp
    src/BuiltInMotion.h
    src/MotionSample.h)
# the performance overlay's texts, places and readings (src/overlay), without its thread
target_sources(melonade-desktop-tests PRIVATE
    tests/PerformanceOverlayTests.cpp
    tests/SystemSourcesTests.cpp
    src/overlay/FrameIntervals.cpp
    src/overlay/FrameIntervals.h
    src/overlay/GpuEngines.cpp
    src/overlay/GpuEngines.h
    src/overlay/OverlayText.cpp
    src/overlay/OverlayText.h
    src/overlay/SysfsText.cpp
    src/overlay/SysfsText.h
    src/overlay/SystemSources.cpp
    src/overlay/SystemSources.h)
# the app's and the desktop's audio drift control (AudioDriftController), plain logic with no audio output
target_sources(melonade-desktop-tests PRIVATE
    tests/AudioDriftControllerTests.cpp
    "${APP_CPP}/AudioDriftController.cpp"
    "${APP_CPP}/AudioDriftController.h")
# the app's and the desktop's frame pacing (renderer/FramePacing), plain logic over the timestamps passed in
target_sources(melonade-desktop-tests PRIVATE
    tests/FramePacingTests.cpp
    "${APP_CPP}/renderer/FramePacing.cpp"
    "${APP_CPP}/renderer/FramePacing.h")
# the app's view for a camera that looks around (renderer/LookAround), plain logic with no GL or JNI
target_sources(melonade-desktop-tests PRIVATE
    "${APP_CPP}/renderer/LookAround.cpp"
    "${APP_CPP}/renderer/LookAround.h")
# the app's Adaptive 3D controller (renderer/Adaptive3DController), plain logic with no GL or JNI
target_sources(melonade-desktop-tests PRIVATE
    tests/Adaptive3DControllerTests.cpp
    tests/Adaptive3DReplayTraces.h
    "${APP_CPP}/renderer/Adaptive3DController.cpp"
    "${APP_CPP}/renderer/Adaptive3DController.h")
# the core's adaptive 3D skip guards (GPU3D_Adaptive.h's AdaptiveSharedWhy), header-only with no GL
target_sources(melonade-desktop-tests PRIVATE
    tests/AdaptiveSharedWhyTests.cpp
    "${CORE_LIB}/src/GPU3D_Adaptive.h")
# the core's precise depth rows (GPU3D_DepthRows.h), header-only
target_sources(melonade-desktop-tests PRIVATE tests/DepthRowsTests.cpp)
# the core's frame interpolation lock (GPU3D_HalfCamera.h's IsSwapRhythmSteady), an inline function with no emulator
target_sources(melonade-desktop-tests PRIVATE
    tests/HalfCameraLockTests.cpp
    "${CORE_LIB}/src/GPU3D_HalfCamera.h")
# the core's Vulkan renderer up to its draw list, which has no Vulkan in it; on Linux too, where the renderer isn't built
target_sources(melonade-desktop-tests PRIVATE
    tests/VulkanDrawListTests.cpp
    tests/VulkanEdgesTests.cpp
    tests/VulkanSceneTests.cpp
    tests/VulkanSunTests.cpp
    tests/VulkanTexelsTests.cpp
    tests/VulkanTexSetsTests.cpp
    tests/VulkanTypesTests.cpp
    "${CORE_LIB}/src/GPU3D_Vulkan_DrawList.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_DrawList.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_Edges.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_Scene.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_Scene.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_Sun.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_Sun.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexScan.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexScan.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexSets.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexSets.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexUpscale.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexUpscale.h"
    "${CORE_LIB}/src/GPU3D_Texcache.cpp"
    "${CORE_LIB}/src/GPU3D_Texcache.h"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexelHeap.cpp"
    "${CORE_LIB}/src/GPU3D_Vulkan_TexelHeap.h"
    "${CORE_LIB}/src/GPU3D_OpenGLTexHeap.cpp"
    "${CORE_LIB}/src/xxhash/xxhash.c"
    "${CORE_LIB}/src/GPU3D_Vulkan_Types.h"
    tools/vkreplay/SceneDumpFormat.h
    tools/vkreplay/SceneDumpInput.h)
# the core's texture upscaling filters (GPU3D_TexUpscale), plain texels in and out with no GPU
target_sources(melonade-desktop-tests PRIVATE
    tests/TexUpscaleTests.cpp
    "${CORE_LIB}/src/GPU3D_TexUpscale.cpp"
    "${CORE_LIB}/src/GPU3D_TexUpscale.h"
    "${CORE_LIB}/src/xbrz/xbrz.cpp")
# as in the core's CMakeLists
set_source_files_properties("${CORE_LIB}/src/xbrz/xbrz.cpp" PROPERTIES COMPILE_OPTIONS -fno-strict-aliasing)
# scene dumps read back, for tests against what OpenGL made of a frame
target_include_directories(melonade-desktop-tests PRIVATE tools/vkreplay)
# the app's GBA save state file layout (GbaStateFile), plain byte handling with no mGBA
target_sources(melonade-desktop-tests PRIVATE
    tests/GbaStateFileTests.cpp
    "${APP_CPP}/GbaStateFile.cpp"
    "${APP_CPP}/GbaStateFile.h")
# the app's GBA RetroAchievements memory peek (GbaMemoryPeek), plain byte reads with no mGBA
target_sources(melonade-desktop-tests PRIVATE
    tests/GbaMemoryPeekTests.cpp
    "${APP_CPP}/GbaMemoryPeek.cpp"
    "${APP_CPP}/GbaMemoryPeek.h")
# the app's GBA sound resampler (GbaAudioResampler), plain arrays with no mGBA
target_sources(melonade-desktop-tests PRIVATE
    tests/GbaAudioResamplerTests.cpp
    "${APP_CPP}/GbaAudioResampler.cpp"
    "${APP_CPP}/GbaAudioResampler.h")
# the RetroAchievements progress framing check (retroachievements/ProgressCheck), against progress rcheevos itself writes
target_sources(melonade-desktop-tests PRIVATE
    tests/ProgressCheckTests.cpp
    "${APP_CPP}/retroachievements/ProgressCheck.cpp"
    "${APP_CPP}/retroachievements/ProgressCheck.h")
# the app's Lua engine (scripting/) against a fake LuaHost and its drawings' picture blend, with the Lua library and the desktop's log, and no core
target_sources(melonade-desktop-tests PRIVATE
    tests/LuaDrawTests.cpp
    tests/LuaEngineTests.cpp
    src/DesktopLog.cpp
    "${APP_CPP}/scripting/LuaDraw.cpp"
    "${APP_CPP}/scripting/LuaDrawApi.cpp"
    "${APP_CPP}/scripting/LuaEngine.cpp"
    "${APP_CPP}/scripting/LuaFolderApi.cpp"
    "${APP_CPP}/scripting/LuaGameApi.cpp"
    "${APP_CPP}/scripting/LuaMemoryApi.cpp"
    "${APP_CPP}/scripting/LuaSandbox.cpp"
    "${APP_CPP}/scripting/LuaScreenApi.cpp"
    "${APP_CPP}/scripting/LuaStateApi.cpp"
    "${APP_CPP}/scripting/LuaStorage.cpp"
    "${APP_CPP}/scripting/LuaStorageApi.cpp"
    "${APP_CPP}/scripting/LuaWideApi.cpp")
target_link_libraries(melonade-desktop-tests PRIVATE lua)
# the atomic file write (FileUtil), which the Lua scripts' saved data uses too
target_sources(melonade-desktop-tests PRIVATE
    tests/FileUtilTests.cpp
    tests/TestLinks.h
    src/FileUtil.cpp
    src/FileUtil.h)
# the app's save writer with the desktop's write of the file
target_sources(melonade-desktop-tests PRIVATE
    tests/SaveManagerTests.cpp
    src/SaveFile.cpp
    "${APP_CPP}/SaveManager.cpp")
# the DS's Wi-Fi (src/NetSetup) on the core's net code, without the emulator
target_sources(melonade-desktop-tests PRIVATE
    tests/NetSetupTests.cpp
    src/NetSetup.cpp
    src/NetSetup.h
    "${APP_CPP}/PlatformCommon.cpp")
target_link_libraries(melonade-desktop-tests PRIVATE net-utils)
# the multiplayer sessions, two in this process over 127.0.0.1
target_sources(melonade-desktop-tests PRIVATE
    tests/LanSessionTests.cpp
    tests/MultiplayerTests.cpp
    src/Multiplayer.cpp
    src/Multiplayer.h
    "${APP_CPP}/LanSession.cpp"
    "${APP_CPP}/LanSession.h")
# a firmware.bin as a start reads it (src/RunOptions.h), with the platform's file calls and log, which the other tests use too
target_sources(melonade-desktop-tests PRIVATE
    tests/FirmwareFileTests.cpp
    src/PlatformBase.cpp
    src/RunOptions.h)
# the firmware's settings and the file for what games change in it, on the core's own firmware
target_sources(melonade-desktop-tests PRIVATE
    tests/FirmwareProfileTests.cpp
    tests/FirmwareStoreTests.cpp
    src/FirmwareProfile.cpp
    src/FirmwareProfile.h
    src/FirmwareStore.cpp
    src/FirmwareStore.h
    "${CORE_LIB}/src/CRC32.cpp"
    "${CORE_LIB}/src/SPI_Firmware.cpp")
# the play time clock and the save backups' names and rules, plain logic
target_sources(melonade-desktop-tests PRIVATE
    tests/PlayTimeTests.cpp
    tests/SaveBackupNamesTests.cpp
    src/PlayTime.cpp
    src/PlayTime.h
    src/SaveBackupNames.cpp
    src/SaveBackupNames.h)
# the app's Pokemon game state gate for the field edge carry (gamestate/GameState.h's isOverworld, inline over the field read's bits)
target_sources(melonade-desktop-tests PRIVATE tests/GameStateTests.cpp)
# the app's map search for Battle Network 5's wide overworld (gamestate/BattleNetworkRing.cpp)
target_sources(melonade-desktop-tests PRIVATE tests/BattleNetworkRingTests.cpp "${APP_CPP}/gamestate/BattleNetworkRing.cpp")
# and Kirby Super Star Ultra's levels
target_sources(melonade-desktop-tests PRIVATE tests/KirbyRingTests.cpp "${APP_CPP}/gamestate/KirbyRing.cpp")

# EXPAND's own drawing for the Battle Network games (BattleNetworkWide.cpp) and the first two's companion, without mGBA
target_sources(melonade-desktop-tests PRIVATE tests/BattleNetworkWideTests.cpp "${APP_CPP}/BattleNetworkWide.cpp"
        "${APP_CPP}/companion/BattleNetworkChips.cpp" "${APP_CPP}/companion/BattleNetworkCompanion.cpp"
        "${APP_CPP}/companion/BattleNetworkMenuArt.cpp" "${APP_CPP}/companion/GbaCompanion.cpp")
# which GL context a start gets and the shaders' version line (src/GLProfile.h, inline)
target_sources(melonade-desktop-tests PRIVATE tests/GLProfileTests.cpp src/GLProfile.h)
# the cheats: their files, their codes and their database (src/cheats)
target_sources(melonade-desktop-tests PRIVATE
    tests/CheatCodeTests.cpp
    tests/CheatDbTests.cpp
    tests/CheatParserTests.cpp
    tests/CheatTestFiles.h
    tests/GbaCheatTests.cpp
    src/cheats/CheatCode.cpp
    src/cheats/CheatDb.cpp
    src/cheats/Cheats.cpp
    src/cheats/CheatText.cpp
    src/cheats/GbaCheats.cpp
    src/cheats/UsrCheatParser.cpp
    src/cheats/XmlCheatParser.cpp
    src/cheats/XmlReader.cpp)
# the library, the save slots, the save backups and the ROM file opener on real files, with what those files need to link
target_sources(melonade-desktop-tests PRIVATE
    tests/FileBrowserTests.cpp
    tests/LibraryCloseTests.cpp
    tests/LibraryReadTests.cpp
    tests/PlayHistoryTests.cpp
    tests/SaveBackupsTests.cpp
    tests/SaveClashTests.cpp
    tests/SaveSlotsTests.cpp
    src/ArtImage.cpp
    src/FileBrowser.cpp
    src/Http.cpp
    src/ImageFile.cpp
    src/Library.cpp
    src/LibraryDb.cpp
    src/MetadataArtRules.cpp
    src/MetadataLibretro.cpp
    src/MetadataRa.cpp
    src/MetadataSync.cpp
    src/RomFile.cpp
    src/RomHashes.cpp
    src/SaveBackups.cpp
    src/SaveClash.cpp
    src/SaveSlots.cpp
    src/Settings.cpp
    "${APP_CPP}/RomIconBuilder.cpp")
target_link_libraries(melonade-desktop-tests PRIVATE miniz lzma7z rhash-rom sqlite3)
if (WIN32)
    target_sources(melonade-desktop-tests PRIVATE tests/WindowsPathTests.cpp tests/WindowsSleepWatchTests.cpp src/SleepWatch.cpp)
    target_link_libraries(melonade-desktop-tests PRIVATE ole32 uuid shell32 windowscodecs winhttp)
else()
    target_sources(melonade-desktop-tests PRIVATE
        tests/LinuxPathTests.cpp
        tests/SleepWatchTests.cpp
        src/Portal.cpp
        src/SleepWatch.cpp)
    target_link_libraries(melonade-desktop-tests PRIVATE PkgConfig::CURL PkgConfig::WEBP PkgConfig::SYSTEMD)
endif()
# after rhash-rom, whose hash.c must win over the one in rcheevos; the progress check tests need rcheevos' runtime and md5
target_link_libraries(melonade-desktop-tests PRIVATE rcheevos)
# the app's dynamic resolution controller (renderer/DynamicResController), plain logic with no GL or JNI
target_sources(melonade-desktop-tests PRIVATE
    tests/DynamicResControllerTests.cpp
    tests/DynamicResReplayTraces.h
    "${APP_CPP}/renderer/DynamicResController.cpp"
    "${APP_CPP}/renderer/DynamicResController.h")
target_include_directories(melonade-desktop-tests PRIVATE "${RCHEEVOS_DIR}/include")
if (WIN32)
    target_sources(melonade-desktop-tests PRIVATE src/overlay/WindowsGpu.cpp src/overlay/WindowsGpu.h)
    target_link_libraries(melonade-desktop-tests PRIVATE bcrypt pdh)
else()
    target_link_libraries(melonade-desktop-tests PRIVATE OpenSSL::Crypto)
endif()
target_include_directories(melonade-desktop-tests PRIVATE "${CORE_LIB}/src")
target_include_directories(melonade-desktop-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party" "${APP_CPP}")
target_compile_options(melonade-desktop-tests PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
# the test files build at -O0: they compile in less than half the time and the run stays far under a second; the tested sources keep the
# build type's flags
file(GLOB DESKTOP_TEST_FILES "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
set_source_files_properties(${DESKTOP_TEST_FILES} PROPERTIES COMPILE_OPTIONS "-O0")
if (MINGW)
    # a console program that runs without MSYS2 on PATH, as the exe does
    target_link_options(melonade-desktop-tests PRIVATE -static-libgcc -static-libstdc++)
    target_link_libraries(melonade-desktop-tests PRIVATE -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic)
endif()

# The tests that need the whole core: which objects its frame interpolation pairs and when a CPU gets its VBlank interrupt. Built only by name, and by
# desktop/build-linux.sh --test, which runs it after the tests above
add_executable(melonade-desktop-core-tests EXCLUDE_FROM_ALL
    tests/Test.h
    tests/TestMain.cpp
    tests/core/HalfCameraPairTests.cpp
    tests/core/VBlankInterruptTests.cpp
    tests/gpu/ConsoleStubs.cpp
    src/PlatformBase.cpp
    "${APP_CPP}/PlatformCommon.cpp"
    gl/pc_gl_loader.cpp)
target_include_directories(melonade-desktop-core-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party" "${APP_CPP}")
target_link_libraries(melonade-desktop-core-tests PRIVATE core)

# The Vulkan renderer's own tools, built only by name: vkreplay draws a dumped 3D frame and compares it with OpenGL's images (no window, no
# emulator), vktest runs the tests that need a GPU, whose number comes from MELONADE_VK_GPU
if (ENABLE_VKRENDERER)
    add_executable(vkreplay EXCLUDE_FROM_ALL
        tools/vkreplay/main.cpp
        tools/vkreplay/Compare.cpp
        tools/vkreplay/Compare.h
        tools/vkreplay/SceneDumpFormat.h
        tools/vkreplay/SceneDumpInput.h)
    add_executable(vktest EXCLUDE_FROM_ALL
        tests/Test.h
        tests/TestMain.cpp
        tests/gpu/ComputeTests.cpp
        tests/gpu/ConsoleStubs.cpp
        tests/gpu/DeviceTests.cpp
        tests/gpu/GpuTest.h
        tests/gpu/PipelinesTests.cpp
        tests/gpu/RendererTests.cpp
        tests/gpu/SharedTests.cpp
        tests/gpu/SunTests.cpp
        tests/gpu/TargetsTests.cpp
        tests/gpu/TexturesTests.cpp)
    foreach (tool vkreplay vktest)
        # what the core's Vulkan files need of a frontend: its log and files, and the GL functions
        target_sources(${tool} PRIVATE src/PlatformBase.cpp "${APP_CPP}/PlatformCommon.cpp" gl/pc_gl_loader.cpp)
        target_include_directories(${tool} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tests"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party" "${CORE_LIB}/src" "${APP_CPP}")
        target_compile_options(${tool} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
        target_link_libraries(${tool} PRIVATE core)
        if (MINGW)
            target_link_options(${tool} PRIVATE -static-libgcc -static-libstdc++)
            target_link_libraries(${tool} PRIVATE -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic)
        endif()
    endforeach()
    # it calls the renderers' own functions, and counts, holds and breaks some
    target_compile_options(vktest PRIVATE -fno-access-control)
    # a hidden window for the tests that share images with OpenGL
    target_link_libraries(vktest PRIVATE SDL2::SDL2)
    if (WIN32)
        # Windows' counters for the GPU memory the tests hold
        target_link_libraries(vktest PRIVATE pdh)
    else()
        # DeviceTests gives the renderer this program as its Vulkan library
        set_target_properties(vktest PROPERTIES ENABLE_EXPORTS ON)
    endif()
endif()
