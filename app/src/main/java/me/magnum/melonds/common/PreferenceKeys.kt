package me.magnum.melonds.common

/** Keys of melonadeDS preferences; each matches its android:key and never changes, as devices save them. */
object PreferenceKeys {
    // pref_video.xml
    const val VIDEO_HIRES_CAPTURE = "video_hires_capture"
    const val VIDEO_FILTER_2D = "video_filter_2d"
    const val VIDEO_SHARPER_ROTATED_2D = "video_sharper_rotated_2d"
    const val VIDEO_EDGE_MARKING = "video_edge_marking"
    const val VIDEO_PRECISE_DEPTH = "video_precise_depth"
    const val VIDEO_GL_SEAMS = "video_gl_seams"
    const val VIDEO_DEBAND = "video_deband"
    const val VIDEO_GBA_SCREEN_COLORS = "video_gba_screen_colors"
    const val VIDEO_SCREEN_SHADOW = "video_screen_shadow"
    const val SHOW_STATUS_BAR = "show_status_bar"
    const val FRAME_PACING_VSYNC = "frame_pacing_vsync"
    const val FRAME_PACING_LOCK_60HZ = "frame_pacing_lock_60hz"
    const val FRAME_PACING_BUFFER = "frame_pacing_buffer"
    const val FRAME_PACING_SMOOTH_30FPS = "frame_pacing_smooth_30fps"
    // "off" or a WidescreenAspect key: what games with no widescreen choice of their own use
    const val WIDESCREEN_DEFAULT = "widescreen_default"
    // No screen since it was merged into VIDEO_DEBAND: only read once, to carry an old "on" over (SharedPreferencesSettingsRepository)
    const val VIDEO_COLOR_DITHERING = "video_color_dithering"

    // pref_input.xml
    const val INPUT_CONTROLLER_STYLE = "input_controller_style"

    // pref_audio.xml
    const val MUTE_FAST_FORWARD_AUDIO = "mute_fast_forward_audio"

    // pref_performance.xml
    const val VIDEO_THREADED_2D = "video_threaded_2d"
    const val ENABLE_PERF_LOGGING = "enable_perf_logging"
    const val PERF_LOG_DIR = "perf_log_dir"
    const val ENABLE_DEBUG_LOG = "enable_debug_log"
    // 0 off, 1 auto, 2 or 3 a forced 3D scene divisor (GPU::Adaptive3D); the debug.melonade.adaptive3d switch overrides it
    const val ADAPTIVE_3D = "adaptive_3d"
    // Debug builds only (hidden and not applied in release builds): debug.melonade.* switches set at game start, see DebugSwitches
    const val DEBUG_SWITCHES = "debug_switches"

    // pref_performance_overlay.xml
    const val PERF_OVERLAY_ENABLED = "perf_overlay_enabled"
    const val PERF_OVERLAY_SCREEN = "perf_overlay_screen"
    const val PERF_OVERLAY_POSITION = "perf_overlay_position"
    const val PERF_OVERLAY_LOOK = "perf_overlay_look"
    const val PERF_OVERLAY_LAYOUT = "perf_overlay_layout"
    const val PERF_OVERLAY_TEXT_SIZE = "perf_overlay_text_size"
    const val PERF_OVERLAY_OPACITY = "perf_overlay_opacity"
    const val PERF_OVERLAY_FPS = "perf_overlay_fps"
    const val PERF_OVERLAY_ONE_PERCENT_LOW = "perf_overlay_one_percent_low"
    const val PERF_OVERLAY_CPU = "perf_overlay_cpu"
    const val PERF_OVERLAY_GPU = "perf_overlay_gpu"
    const val PERF_OVERLAY_RAM = "perf_overlay_ram"
    const val PERF_OVERLAY_GPU_MEMORY = "perf_overlay_gpu_memory"
    const val PERF_OVERLAY_TEMPERATURE = "perf_overlay_temperature"
    const val PERF_OVERLAY_FRAME_TIME_GRAPH = "perf_overlay_frame_time_graph"
    // No screen since the performance overlay replaced the FPS counter: only read once, to carry it over (SharedPreferencesSettingsRepository)
    const val FPS_COUNTER_POSITION = "fps_counter_position"

    // pref_save_files.xml
    const val VIDEO_LUA_DRAWINGS_IN_STATE_PICTURES = "video_lua_drawings_in_state_pictures"
    const val SAVE_BACKUP_ON_GAME_START = "save_backup_on_game_start"
    const val SAVE_BACKUP_ON_STATE_LOAD = "save_backup_on_state_load"
    const val SAVE_BACKUPS_TO_KEEP = "save_backups_to_keep"

    // pref_system.xml
    const val SYNC_RTC_TO_DEVICE = "sync_rtc_to_device"

    // pref_retroachievements.xml
    const val DOWNLOAD_COVERS = "download_covers"
    // No screen since DOWNLOAD_COVERS replaced it: only read, as an "off" there still means No (SharedPreferencesSettingsRepository)
    const val LIBRETRO_METADATA_ENABLED = "libretro_metadata_enabled"

    // pref_appearance.xml
    const val TERMINAL_ACCENT = "terminal_accent"
    const val APP_ICON = "app_icon"
    const val TERMINAL_EFFECTS = "terminal_effects"
    const val TERMINAL_CRESTS = "terminal_crests"
    const val DUAL_SCREEN_LAYOUT = "second_screen_splash"
    const val GBA_GAME_SCREEN = "gba_game_screen"

    // pref_companion.xml
    const val GAME_PANELS = "game_panels"
    const val COMPANION_APP = "companion_app"
    const val COVER_MASCOT = "cover_mascot"

    // Section headers hold no value; the Renderer key dates from when it was called 3D rendering.
    const val CATEGORY_DISPLAY_3D_RENDERING = "category_display_3d_rendering" // pref_video.xml
    const val CATEGORY_DISPLAY_ENHANCEMENTS = "category_display_enhancements" // pref_video.xml
    const val CATEGORY_CONTROLS_VIBRATION = "category_controls_vibration" // pref_input.xml
    const val CATEGORY_PERFORMANCE_DEVICE = "category_performance_device" // pref_performance.xml

    // ROM list layout (list or grid), set from the launcher's view menu, with no preference screen
    const val ROM_LIST_VIEW_MODE = "rom_list_view_mode"

    // The IP address typed last in the pause menu's Multiplayer page, with no preference screen
    const val MULTIPLAYER_ADDRESS = "multiplayer_address"

    // Timestamp (ms) of the newest process exit already looked at by ExitReasonReporter, with no preference screen
    const val DEBUG_LAST_REPORTED_EXIT_MS = "debug_last_reported_exit_ms"

    // Layout editor state, with no preference screen
    const val LAYOUT_EDITOR_SNAP_TO_GRID = "layout_editor_snap_to_grid"
    const val LAYOUT_EDITOR_GRID_SIZE = "layout_editor_grid_size"
    const val LAYOUT_EDITOR_ITEM_PANEL_EXPANDED = "layout_editor_item_panel_expanded"
    // Followed by the button's target and the orientation
    const val LAYOUT_EDITOR_MENU_BUTTON_PREFIX = "layout_editor_menu_button"
}
