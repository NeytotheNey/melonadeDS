# GBA games for the Android app (app/CMakeLists.txt) and the desktop (desktop/CMakeLists.txt): GbaCore, EXPAND (gbawide/) and the mGBA library they run, once,
# because with other compile definitions struct mCore has another layout and the program breaks without a compiler message.

set(GBA_CORE_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Adds GbaCore and mGBA to [target]; any argument after it goes before mgba in target_link_libraries (PRIVATE)
function(add_gba_core target)
    target_sources(${target} PRIVATE
            "${GBA_CORE_DIR}/BattleNetworkWide.cpp"
            "${GBA_CORE_DIR}/GbaAudioResampler.cpp"
            "${GBA_CORE_DIR}/GbaCore.cpp"
            "${GBA_CORE_DIR}/GbaMemoryPeek.cpp"
            "${GBA_CORE_DIR}/GbaStateFile.cpp"
            "${GBA_CORE_DIR}/GbaWideView.cpp"
            "${GBA_CORE_DIR}/companion/BattleNetworkChips.cpp"
            "${GBA_CORE_DIR}/companion/BattleNetworkCompanion.cpp"
            "${GBA_CORE_DIR}/companion/BattleNetworkMenuArt.cpp"
            "${GBA_CORE_DIR}/companion/GbaCompanion.cpp"
            "${GBA_CORE_DIR}/gbawide/NoGameBoy.c"
            "${GBA_CORE_DIR}/gbawide/pk_wide.c")

    # EXCLUDE_FROM_ALL selects mGBA's library-only path, which reads plain variables; they end with this function
    set(BINARY_NAME mgba)
    set(M_CORE_GBA ON)
    set(M_CORE_GB OFF)
    set(ENABLE_SCRIPTING OFF)
    set(USE_LUA OFF)
    set(ENABLE_DEBUGGERS OFF)
    set(ENABLE_GDB_STUB OFF)
    set(USE_EDITLINE OFF)
    foreach(feature FFMPEG ZLIB MINIZIP PNG LIBZIP SQLITE3 ELF JSON_C FREETYPE LZMA DISCORD_RPC EPOXY)
        set(USE_${feature} OFF)
    endforeach()
    foreach(build GL GLES2 GLES3 LIBRETRO PERF TEST SUITE CINEMA HEADLESS EXAMPLE PYTHON DOCGEN MAINTAINER_TOOLS)
        set(BUILD_${build} OFF)
    endforeach()
    add_subdirectory("${GBA_CORE_DIR}/mgba" "${CMAKE_CURRENT_BINARY_DIR}/mgba" EXCLUDE_FROM_ALL)
    target_link_libraries(${target} ${ARGN} mgba)
    # GbaCore.cpp's guard for mGBA's wait loop search
    target_link_options(${target} PRIVATE "-Wl,--wrap=ARMDecodeThumb")
    # mGBA's headers need the definitions it keeps to its own directory and target (ENABLE_DIRECTORIES changes struct mCore), so the files that include them get the same
    get_directory_property(MGBA_DIRECTORY_DEFINITIONS DIRECTORY "${GBA_CORE_DIR}/mgba" COMPILE_DEFINITIONS)
    get_target_property(MGBA_TARGET_DEFINITIONS mgba COMPILE_DEFINITIONS)
    set(MGBA_DEFINITIONS ${MGBA_DIRECTORY_DEFINITIONS} ${MGBA_TARGET_DEFINITIONS})
    # EXPAND's largest view with GbaWideView::MAX_BORDER around it, which sizes PokeDaisy's static buffers, and mGBA constants with the names PokeDaisy's mGBA version has
    set(GBA_WIDE_DEFINITIONS PK_WIDE_MAX_VIEW_W=824 PK_WIDE_MAX_VIEW_H=696
            SIZE_WORKING_RAM=GBA_SIZE_EWRAM SIZE_WORKING_IRAM=GBA_SIZE_IWRAM BASE_PALETTE_RAM=GBA_BASE_PALETTE_RAM)
    set_source_files_properties("${GBA_CORE_DIR}/GbaCore.cpp" PROPERTIES COMPILE_DEFINITIONS "${MGBA_DEFINITIONS}")
    set_source_files_properties("${GBA_CORE_DIR}/GbaWideView.cpp" "${GBA_CORE_DIR}/gbawide/pk_wide.c" "${GBA_CORE_DIR}/gbawide/NoGameBoy.c"
            PROPERTIES COMPILE_DEFINITIONS "${MGBA_DEFINITIONS};${GBA_WIDE_DEFINITIONS}")
    # A copied file, so its warnings are not ours to fix
    set_source_files_properties("${GBA_CORE_DIR}/gbawide/pk_wide.c" PROPERTIES COMPILE_OPTIONS "-w")
endfunction()
