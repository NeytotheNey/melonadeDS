package me.magnum.melonds.impl

import android.content.Context
import android.content.SharedPreferences
import android.content.SharedPreferences.OnSharedPreferenceChangeListener
import android.net.Uri
import android.util.Log
import androidx.core.content.edit
import androidx.core.net.toUri
import androidx.documentfile.provider.DocumentFile
import java.io.File
import java.io.FileNotFoundException
import java.util.UUID
import kotlin.math.pow
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.conflate
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.shareIn
import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.decodeFromStream
import kotlinx.serialization.json.encodeToStream
import me.magnum.melonds.BuildConfig
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.common.defaultRewindWindowSteps
import me.magnum.melonds.impl.uridelegates.ChildDocument
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.AppIcon
import me.magnum.melonds.domain.model.AudioBitrate
import me.magnum.melonds.domain.model.AudioInterpolation
import me.magnum.melonds.domain.model.AudioLatency
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.EmulatorConfiguration
import me.magnum.melonds.domain.model.FirmwareConfiguration
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.MacAddress
import me.magnum.melonds.domain.model.MicSource
import me.magnum.melonds.domain.model.PerformanceMonitor
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.TerminalEffects
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.model.RendererConfiguration
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SaveStateLocation
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.camera.DSiCameraSourceType
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.backup.SettingsBackupFormat.CONTROLLER_FILE
import me.magnum.melonds.impl.dtos.input.ControllerConfigurationDto
import me.magnum.melonds.impl.emulator.SaveBackupNames
import me.magnum.melonds.impl.input.ControllerConfigurationFactory
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.domain.model.Theme
import me.magnum.melonds.utils.enumValueOfIgnoreCaseOrNull
import me.magnum.melonds.utils.supportsJit
import me.magnum.melonds.utils.writeFileAtomically

class SharedPreferencesSettingsRepository(
    private val context: Context,
    private val preferences: SharedPreferences,
    private val controllerConfigurationFactory: ControllerConfigurationFactory,
    private val json: Json,
    private val uriHandler: UriHandler,
    preferencesCoroutineScope: CoroutineScope,
) : SettingsRepository, OnSharedPreferenceChangeListener {

    companion object {
        private const val TAG = "SPSettingsRepository"
        // Same default as the theme preference in pref_appearance.xml
        private const val DEFAULT_THEME = "system"
    }

    @OptIn(ExperimentalSerializationApi::class)
    private val controllerConfiguration by lazy {
        val initialConfiguration = try {
            val configFile = File(context.filesDir, CONTROLLER_FILE)
            configFile.inputStream().use {
                val loadedConfiguration = json.decodeFromStream<ControllerConfigurationDto>(it)
                loadedConfiguration.toControllerConfiguration()
            }
        } catch (_: FileNotFoundException) {
            controllerConfigurationFactory.buildDefaultControllerConfiguration()
        } catch (e: Exception) {
            Log.e(TAG, "Failed to load the controller configuration. Using the default one", e)
            controllerConfigurationFactory.buildDefaultControllerConfiguration()
        }

        MutableStateFlow(initialConfiguration)
    }
    private val preferenceSharedFlows = mutableMapOf<String, MutableSharedFlow<Unit>>()
    private val renderConfigurationFlow: SharedFlow<RendererConfiguration>

    init {
        preferences.registerOnSharedPreferenceChangeListener(this)
        setDefaultThemeIfRequired()
        setDefaultMacAddressIfRequired()
        moveColorDitheringIntoDeband()
        moveFpsCounterIntoPerformanceOverlay()

        // combine() takes at most 5 typed flows, so related settings are grouped first
        val lookSettingsFlow = combine(
            getVideoFiltering(),
            isDebandEnabled(),
            isDsScreenColorsEnabled(),
            isGbaScreenColorsEnabled(),
            isScreenShadowEnabled(),
        ) { filtering, deband, dsScreenColors, gbaScreenColors, screenShadow ->
            LookSettings(filtering, deband, dsScreenColors, gbaScreenColors, screenShadow)
        }
        val threadingSettingsFlow = combine(
            isThreadedRenderingEnabled(),
            isThreaded2dRenderingEnabled(),
        ) { threadedRenderingEnabled, threaded2dRenderingEnabled ->
            Pair(threadedRenderingEnabled, threaded2dRenderingEnabled)
        }
        val accuracySettingsFlow = combine(
            isPreciseDepthEnabled(),
            isGlSeamsEnabled(),
        ) { preciseDepthEnabled, glSeamsEnabled ->
            Pair(preciseDepthEnabled, glSeamsEnabled)
        }
        val gpuExtrasFlow = combine(
            isHiresCaptureEnabled(),
            isFilter2dEnabled(),
            isEdgeMarkingEnabled(),
            isSharperRotated2dEnabled(),
            accuracySettingsFlow,
        ) { hiresCaptureEnabled, filter2dEnabled, edgeMarkingEnabled, sharperRotated2dEnabled, (preciseDepthEnabled, glSeamsEnabled) ->
            GpuExtras(hiresCaptureEnabled, filter2dEnabled, edgeMarkingEnabled, sharperRotated2dEnabled, preciseDepthEnabled, glSeamsEnabled)
        }
        renderConfigurationFlow = combine(
            getVideoRenderer(),
            lookSettingsFlow,
            threadingSettingsFlow,
            gpuExtrasFlow,
            getVideoInternalResolutionScaling(),
        ) { renderer, look, (threadedRenderingEnabled, threaded2dRenderingEnabled), gpuExtras, resolutionScaling ->
            RendererConfiguration(
                renderer, look.filtering, look.deband, look.dsScreenColors, look.gbaScreenColors, look.screenShadow,
                threadedRenderingEnabled, threaded2dRenderingEnabled, gpuExtras.hiresCapture, gpuExtras.filter2d, resolutionScaling,
                gpuExtras.edgeMarking, gpuExtras.sharperRotated2d, gpuExtras.preciseDepth, gpuExtras.glSeams,
            )
        }.conflate().shareIn(preferencesCoroutineScope, SharingStarted.Lazily, replay = 1)
    }

    private fun setDefaultThemeIfRequired() {
        if (preferences.getString("theme", null) != null)
            return

        preferences.edit {
            putString("theme", DEFAULT_THEME)
        }
    }

    // Old "smooth gradients" folds into deband for Compute users; the old key is removed so this runs once
    private fun moveColorDitheringIntoDeband() {
        if (!preferences.contains(PreferenceKeys.VIDEO_COLOR_DITHERING)) {
            return
        }

        val colorDithering = preferences.getBoolean(PreferenceKeys.VIDEO_COLOR_DITHERING, false)
        // As getVideoRenderer() reads it
        val isCompute = preferences.getString("video_renderer", "software") == "compute"
        preferences.edit {
            if (colorDithering && isCompute && !preferences.getBoolean(PreferenceKeys.VIDEO_DEBAND, false)) {
                putBoolean(PreferenceKeys.VIDEO_DEBAND, true)
            }
            remove(PreferenceKeys.VIDEO_COLOR_DITHERING)
        }
    }

    // A shown FPS counter becomes the overlay with only FPS ticked, in the nearest top-screen corner; the old key is removed so this runs once
    private fun moveFpsCounterIntoPerformanceOverlay() {
        if (!preferences.contains(PreferenceKeys.FPS_COUNTER_POSITION)) {
            return
        }

        val position = preferences.getString(PreferenceKeys.FPS_COUNTER_POSITION, null)
        val corner = when (position) {
            "top_left", "top_center" -> "top_left"
            "top_right" -> "top_right"
            "bottom_left", "bottom_center" -> "bottom_left"
            "bottom_right" -> "bottom_right"
            else -> null
        }
        preferences.edit {
            if (corner != null) {
                putBoolean(PreferenceKeys.PERF_OVERLAY_ENABLED, true)
                putString(PreferenceKeys.PERF_OVERLAY_SCREEN, "top")
                putString(PreferenceKeys.PERF_OVERLAY_POSITION, corner)
                putBoolean(PreferenceKeys.PERF_OVERLAY_FPS, true)
                putBoolean(PreferenceKeys.PERF_OVERLAY_ONE_PERCENT_LOW, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_CPU, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_GPU, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_RAM, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_GPU_MEMORY, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_TEMPERATURE, false)
                putBoolean(PreferenceKeys.PERF_OVERLAY_FRAME_TIME_GRAPH, false)
            }
            remove(PreferenceKeys.FPS_COUNTER_POSITION)
        }
    }

    private fun setDefaultMacAddressIfRequired() {
        if (preferences.getString("internal_mac_address", null) != null) {
            return
        }

        val macAddress = MacAddress.randomDsAddress()
        preferences.edit {
            putString("internal_mac_address", macAddress.toString())
        }
    }

    override suspend fun getEmulatorConfiguration(isDsBiosRequired: Boolean): EmulatorConfiguration {
        val consoleType = getDefaultConsoleType()
        val useCustomBios = useCustomBios()
        val dsBiosDirUri = getDsBiosDirectory()
        val dsiBiosDirUri = getDsiBiosDirectory()

        // DS mode needs the DS BIOS folder only with a custom BIOS, DSi mode needs both folders
        if (isDsBiosRequired && ((consoleType == ConsoleType.DS && useCustomBios && dsBiosDirUri == null) || (consoleType == ConsoleType.DSi && (dsBiosDirUri == null || dsiBiosDirUri == null))))
            throw IllegalStateException("BIOS directory not set")

        // Both folders are always listed: a game's own console type, a firmware boot and the DSiWare manager use them whatever the default console is
        val listings = HashMap<Uri, List<ChildDocument>>()
        fun biosFile(directoryUri: Uri?, fileName: String): Uri? {
            directoryUri ?: return null
            // A failed listing finds nothing, as findFile() did
            val children = listings.getOrPut(directoryUri) { uriHandler.listChildren(directoryUri).orEmpty() }
            return children.firstOrNull { it.name == fileName }?.uri
        }

        return EmulatorConfiguration(
            useCustomBios = useCustomBios(),
            showBootScreen = showBootScreen(),
            dsBios7Uri = biosFile(dsBiosDirUri, "bios7.bin"),
            dsBios9Uri = biosFile(dsBiosDirUri, "bios9.bin"),
            dsFirmwareUri = biosFile(dsBiosDirUri, "firmware.bin"),
            dsiBios7Uri = biosFile(dsiBiosDirUri, "bios7.bin"),
            dsiBios9Uri = biosFile(dsiBiosDirUri, "bios9.bin"),
            dsiFirmwareUri = biosFile(dsiBiosDirUri, "firmware.bin"),
            dsiNandUri = biosFile(dsiBiosDirUri, "nand.bin"),
            internalDirectory = context.filesDir.absolutePath,
            cacheDirectory = context.cacheDir.absolutePath,
            pgoDumpDirectory = if (BuildConfig.PGO_GENERATE) (context.getExternalFilesDir(null) ?: context.filesDir).absolutePath else null,
            fastForwardSpeedMultiplier = getFastForwardSpeedMultiplier(),
            adaptive3DMode = getAdaptive3DMode(),
            dynamicResEnabled = isDynamicResEnabled(),
            framePacingVsyncEnabled = isFramePacingVsyncEnabled(),
            framePacingBufferEnabled = isFramePacingBufferEnabled(),
            framePacingSmooth30FpsEnabled = isFramePacingSmooth30FpsEnabled(),
            rewindEnabled = isRewindEnabled(),
            rewindPeriodSeconds = getRewindPeriod(),
            rewindWindowSeconds = getRewindWindow(),
            useJit = isJitEnabled(),
            syncRtcToDevice = preferences.getBoolean(PreferenceKeys.SYNC_RTC_TO_DEVICE, true),
            luaDrawingsInScreenshots = preferences.getBoolean(PreferenceKeys.VIDEO_LUA_DRAWINGS_IN_STATE_PICTURES, false),
            // Per game, set from the ROM's config when one is launched
            wideViewWidth = 0,
            consoleType = consoleType,
            soundEnabled = isSoundEnabled(),
            muteFastForwardAudio = shouldMuteFastForwardAudio(),
            audioInterpolation = getAudioInterpolation(),
            audioBitrate = getAudioBitrate(),
            volume = getVolume(),
            audioLatency = AudioLatency.LOW,
            micSource = getMicSource(),
            firmwareConfiguration = getFirmwareConfiguration(),
            rendererConfiguration = renderConfigurationFlow.first(),
        )
    }

    override fun getTheme(): Theme {
        return enumPreference("theme", Theme.SYSTEM)
    }

    override fun getTerminalStyle(): TerminalStyle {
        return TerminalStyle(
            accent = TerminalAccent.fromPreferenceValue(preferences.getString(PreferenceKeys.TERMINAL_ACCENT, null)),
            effects = TerminalEffects.fromPreferenceValue(preferences.getString(PreferenceKeys.TERMINAL_EFFECTS, null)),
            crests = preferences.getBoolean(PreferenceKeys.TERMINAL_CRESTS, true),
            manila = getTheme() == Theme.MANILA,
        )
    }

    override fun getAppIcon(): AppIcon {
        return AppIcon.fromPreferenceValue(preferences.getString(PreferenceKeys.APP_ICON, null))
    }

    override fun isDualScreenLayoutEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.DUAL_SCREEN_LAYOUT, false)
    }

    override fun getGbaGameScreen(): GbaGameScreen {
        return enumValueOfIgnoreCaseOrNull<GbaGameScreen>(preferences.getString(PreferenceKeys.GBA_GAME_SCREEN, "top")) ?: GbaGameScreen.TOP
    }

    override fun areGamePanelsEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.GAME_PANELS, false)
    }

    override fun getCompanionApp(): String? {
        return preferences.getString(PreferenceKeys.COMPANION_APP, "")?.takeUnless { it.isEmpty() || it == CompanionApps.MASCOT }
    }

    override fun isMascotCompanion(): Boolean {
        return preferences.getString(PreferenceKeys.COMPANION_APP, "") == CompanionApps.MASCOT
    }

    override fun isCoverMascotEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.COVER_MASCOT, false)
    }

    override fun getFastForwardSpeedMultiplier(): Float {
        val speedMultiplierPreference = preferences.getString("fast_forward_speed_multiplier", "-1")!!
        // A value from a restored backup or another build that isn't a number falls back to the default
        return speedMultiplierPreference.toFloatOrNull() ?: -1f
    }

    override fun getAdaptive3DMode(): Int {
        val modePreference = preferences.getString(PreferenceKeys.ADAPTIVE_3D, "0")!!
        // A value from a restored backup or an older build that isn't one of the list's falls back to off
        return modePreference.toIntOrNull()?.takeIf { it in 0..3 } ?: 0
    }

    // Hidden until the feature is finished: always off, so a value stored by an older build can't turn it on. debug.melonade.dynres
    // still turns it on in debug builds (MelonInstance::updateRenderer)
    override fun isDynamicResEnabled(): Boolean {
        return false
    }

    override fun isRewindEnabled(): Boolean {
        return preferences.getBoolean("enable_rewind", false)
    }

    override fun getRewindWindowPosition(): RewindWindowPosition {
        return enumPreference("rewind_window_position", RewindWindowPosition.BOTTOM)
    }

    override fun isSustainedPerformanceModeEnabled(): Boolean {
        return preferences.getBoolean("enable_sustained_performance", false)
    }

    override fun isFramePacingVsyncEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.FRAME_PACING_VSYNC, true)
    }

    override fun isFramePacingLock60HzEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.FRAME_PACING_LOCK_60HZ, true)
    }

    override fun isFramePacingBufferEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.FRAME_PACING_BUFFER, true)
    }

    override fun isFramePacingSmooth30FpsEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.FRAME_PACING_SMOOTH_30FPS, false)
    }

    override fun isPerformanceLoggingEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.ENABLE_PERF_LOGGING, false)
    }

    override fun getPerformanceLogDirectory(): Uri? {
        val dirPreference = preferences.getStringSet(PreferenceKeys.PERF_LOG_DIR, null)?.firstOrNull()
        return dirPreference?.toUri()
    }

    override fun isDebugLogEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.ENABLE_DEBUG_LOG, false)
    }

    override fun getDebugSwitches(): String {
        return preferences.getString(PreferenceKeys.DEBUG_SWITCHES, "") ?: ""
    }

    override fun getRomSearchDirectories(): Array<Uri> {
        val dirPreference = preferences.getStringSet("rom_search_dirs", emptySet())
        return dirPreference?.map { it.toUri() }?.toTypedArray() ?: emptyArray()
    }

    override fun clearRomSearchDirectories() {
        preferences.edit {
            putStringSet("rom_search_dirs", null)
        }
    }

    override fun getRomIconFiltering(): RomIconFiltering {
        return enumPreference("rom_icon_filtering", RomIconFiltering.NONE)
    }

    override fun getRomCacheMaxSize(): SizeUnit {
        // Default cache size step is 3, or 1GB
        val cacheSizeStepPreference = preferences.getInt("rom_cache_max_size", 3)
        // Cache size is 128MB * (cacheSizeStepPreference ^ 2)
        return SizeUnit.MB(128) * 2.toDouble().pow(cacheSizeStepPreference).toLong()
    }
    override fun getDefaultConsoleType(): ConsoleType {
        return enumPreference("console_type", ConsoleType.DS)
    }

    override fun getFirmwareConfiguration(): FirmwareConfiguration {
        val birthdayPreference = preferences.getString("firmware_settings_birthday", "01/01")!!
        val parts = birthdayPreference.split("/")
        val birthday = if (parts.size != 2) {
            Pair(1, 1)
        } else {
            val day = parts[0].toIntOrNull() ?: 1
            val month = parts[1].toIntOrNull() ?: 1
            Pair(day, month)
        }

        val useCustomBios = useCustomBios()
        var macAddress: String? = null
        val randomizeMacAddress = if (useCustomBios) {
            preferences.getBoolean("custom_randomize_mac_address", false)
        } else {
            var randomize = preferences.getBoolean("internal_randomize_mac_address", false)

            if (!randomize) {
                macAddress = preferences.getString("internal_mac_address", null)
                // If the MAC address is not defined, enable MAC address randomization
                if (macAddress == null) {
                    randomize = true
                }
            }
            randomize
        }

        return FirmwareConfiguration(
                preferences.getString("firmware_settings_nickname", "Player")!!,
                preferences.getString("firmware_settings_message", "Hello!")!!,
                // A value from a restored backup or another build that isn't a number falls back to the default
                preferences.getString("firmware_settings_language", "1")!!.toIntOrNull() ?: 1,
                preferences.getInt("firmware_settings_colour", 0),
                birthday.second,
                birthday.first,
                randomizeMacAddress,
                macAddress
        )
    }

    override fun getMultiplayerAddress(): String = preferences.getString(PreferenceKeys.MULTIPLAYER_ADDRESS, "").orEmpty()

    override fun setMultiplayerAddress(address: String) {
        preferences.edit { putString(PreferenceKeys.MULTIPLAYER_ADDRESS, address) }
    }

    override fun useCustomBios(): Boolean {
        return preferences.getBoolean("use_custom_bios", false)
    }

    override fun getDsBiosDirectory(): Uri? {
        val dirPreference = preferences.getStringSet("bios_dir", null)?.firstOrNull()
        return dirPreference?.toUri()
    }

    override fun getDsiBiosDirectory(): Uri? {
        val dirPreference = preferences.getStringSet("dsi_bios_dir", null)?.firstOrNull()
        return dirPreference?.toUri()
    }

    override fun showBootScreen(): Boolean {
        return preferences.getBoolean("show_bios", false)
    }

    override fun isJitEnabled(): Boolean {
        val defaultJitEnabled = supportsJit()
        return preferences.getBoolean("enable_jit", defaultJitEnabled)
    }

    override fun getVideoRenderer(): Flow<VideoRenderer> {
        return getOrCreatePreferenceSharedFlow("video_renderer") {
            enumPreference("video_renderer", VideoRenderer.SOFTWARE)
        }
    }

    override fun getVideoInternalResolutionScaling(): Flow<Int> {
        return getOrCreatePreferenceSharedFlow("video_internal_resolution") {
            val internalResolutionPreference = preferences.getString("video_internal_resolution", "1")!!
            internalResolutionPreference.toIntOrNull() ?: 1
        }
    }

    override fun getVideoFiltering(): Flow<VideoFiltering> {
        return getOrCreatePreferenceSharedFlow("video_filtering") {
            enumPreference("video_filtering", VideoFiltering.NONE)
        }
    }

    // video_ds_screen_colors is gone from settings, so it reads as off; the stored value is left alone
    override fun isDsScreenColorsEnabled(): Flow<Boolean> {
        return flowOf(false)
    }

    override fun isGbaScreenColorsEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_GBA_SCREEN_COLORS) {
            preferences.getBoolean(PreferenceKeys.VIDEO_GBA_SCREEN_COLORS, false)
        }
    }

    override fun isDebandEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_DEBAND) {
            preferences.getBoolean(PreferenceKeys.VIDEO_DEBAND, false)
        }
    }

    override fun isScreenShadowEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_SCREEN_SHADOW) {
            preferences.getBoolean(PreferenceKeys.VIDEO_SCREEN_SHADOW, false)
        }
    }

    override fun isThreadedRenderingEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow("enable_threaded_rendering") {
            preferences.getBoolean("enable_threaded_rendering", true)
        }
    }

    override fun isThreaded2dRenderingEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_THREADED_2D) {
            preferences.getBoolean(PreferenceKeys.VIDEO_THREADED_2D, false)
        }
    }

    override fun isHiresCaptureEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_HIRES_CAPTURE) {
            preferences.getBoolean(PreferenceKeys.VIDEO_HIRES_CAPTURE, true)
        }
    }

    override fun isEdgeMarkingEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_EDGE_MARKING) {
            preferences.getBoolean(PreferenceKeys.VIDEO_EDGE_MARKING, true)
        }
    }

    override fun isFilter2dEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_FILTER_2D) {
            preferences.getBoolean(PreferenceKeys.VIDEO_FILTER_2D, false)
        }
    }

    override fun isSharperRotated2dEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_SHARPER_ROTATED_2D) {
            preferences.getBoolean(PreferenceKeys.VIDEO_SHARPER_ROTATED_2D, false)
        }
    }

    override fun isPreciseDepthEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_PRECISE_DEPTH) {
            preferences.getBoolean(PreferenceKeys.VIDEO_PRECISE_DEPTH, false)
        }
    }

    override fun isGlSeamsEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.VIDEO_GL_SEAMS) {
            preferences.getBoolean(PreferenceKeys.VIDEO_GL_SEAMS, false)
        }
    }

    override fun getDefaultWidescreenAspect(): Flow<WidescreenAspect?> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.WIDESCREEN_DEFAULT) {
            // "off", or a value no list entry has (a restored backup), is off
            WidescreenAspect.fromKey(preferences.getString(PreferenceKeys.WIDESCREEN_DEFAULT, "off"))
        }
    }

    override fun getPerformanceOverlaySettings(): PerformanceOverlaySettings {
        val monitors = buildSet {
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_FPS, true)) add(PerformanceMonitor.FPS)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_ONE_PERCENT_LOW, true)) add(PerformanceMonitor.ONE_PERCENT_LOW)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_CPU, true)) add(PerformanceMonitor.CPU)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_GPU, true)) add(PerformanceMonitor.GPU)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_RAM, true)) add(PerformanceMonitor.RAM)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_GPU_MEMORY, false)) add(PerformanceMonitor.GPU_MEMORY)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_TEMPERATURE, true)) add(PerformanceMonitor.TEMPERATURE)
            if (preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_FRAME_TIME_GRAPH, true)) add(PerformanceMonitor.FRAME_TIME_GRAPH)
        }
        return PerformanceOverlaySettings(
            isEnabled = preferences.getBoolean(PreferenceKeys.PERF_OVERLAY_ENABLED, false),
            // A value from a restored backup or a newer build that isn't one of the list's falls back to the default
            screen = enumValueOfIgnoreCaseOrNull<PerformanceOverlaySettings.Screen>(preferences.getString(PreferenceKeys.PERF_OVERLAY_SCREEN, "top"))
                ?: PerformanceOverlaySettings.Screen.TOP,
            corner = enumValueOfIgnoreCaseOrNull<PerformanceOverlaySettings.Corner>(preferences.getString(PreferenceKeys.PERF_OVERLAY_POSITION, "top_left"))
                ?: PerformanceOverlaySettings.Corner.TOP_LEFT,
            look = enumValueOfIgnoreCaseOrNull<PerformanceOverlaySettings.Look>(preferences.getString(PreferenceKeys.PERF_OVERLAY_LOOK, "minimal"))
                ?: PerformanceOverlaySettings.Look.MINIMAL,
            layout = enumValueOfIgnoreCaseOrNull<PerformanceOverlaySettings.Layout>(preferences.getString(PreferenceKeys.PERF_OVERLAY_LAYOUT, "single_line"))
                ?: PerformanceOverlaySettings.Layout.SINGLE_LINE,
            textSize = enumValueOfIgnoreCaseOrNull<PerformanceOverlaySettings.TextSize>(preferences.getString(PreferenceKeys.PERF_OVERLAY_TEXT_SIZE, "medium"))
                ?: PerformanceOverlaySettings.TextSize.MEDIUM,
            opacityPercent = preferences.getInt(PreferenceKeys.PERF_OVERLAY_OPACITY, 60).coerceIn(0, 100),
            monitors = monitors,
        )
    }

    override fun showStatusBar(): Boolean {
        return preferences.getBoolean(PreferenceKeys.SHOW_STATUS_BAR, false)
    }

    override fun getDSiCameraSource(): DSiCameraSourceType {
        return enumPreference("dsi_camera_source", DSiCameraSourceType.PHYSICAL_CAMERAS)
    }

    override fun getDSiCameraStaticImage(): Uri? {
        val staticImagePreference = preferences.getStringSet("dsi_camera_static_image", null)?.firstOrNull()
        return staticImagePreference?.toUri()
    }

    override fun isSoundEnabled(): Boolean {
        return preferences.getBoolean("sound_enabled", true)
    }

    override fun shouldMuteFastForwardAudio(): Boolean {
        return preferences.getBoolean(PreferenceKeys.MUTE_FAST_FORWARD_AUDIO, true)
    }

    private fun getRewindPeriod(): Int {
        return preferences.getInt("rewind_period", 10)
    }

    private fun getRewindWindow(): Int {
        val steps = if (preferences.contains("rewind_window")) preferences.getInt("rewind_window", 0) else defaultRewindWindowSteps(context)
        return steps * 10
    }

    private fun getVolume(): Int {
        return preferences.getInt("volume", 256).coerceIn(0, 256)
    }

    private fun getAudioInterpolation(): AudioInterpolation {
        return enumPreference("audio_interpolation", AudioInterpolation.NONE)
    }

    private fun getAudioBitrate(): AudioBitrate {
        return enumPreference("audio_bitrate", AudioBitrate.AUTO)
    }

    override fun getAudioLatency(): AudioLatency {
        return enumPreference("audio_latency", AudioLatency.MEDIUM)
    }

    override fun getMicSource(): MicSource {
        return enumPreference("mic_source", MicSource.BLOW)
    }

    override fun getRomSortingMode(): SortingMode {
        return enumPreference("rom_sorting_mode", SortingMode.ALPHABETICALLY)
    }

    override fun getRomListViewMode(): RomListViewMode {
        val viewModePreference = preferences.getString(PreferenceKeys.ROM_LIST_VIEW_MODE, "list")!!
        return enumValueOfIgnoreCaseOrNull<RomListViewMode>(viewModePreference) ?: RomListViewMode.LIST
    }

    override fun getRomSortingOrder(): SortingOrder {
        return enumValueOfIgnoreCaseOrNull<SortingOrder>(preferences.getString("rom_sorting_order", null)) ?: getRomSortingMode().defaultOrder
    }

    override fun saveNextToRomFile(): Boolean {
        return preferences.getBoolean("use_rom_dir", true)
    }

    override fun getSaveFileDirectory(): Uri? {
        val dirPreference = preferences.getStringSet("sram_dir", null)?.firstOrNull()
        return dirPreference?.toUri()
    }

    override fun getSaveFileDirectory(rom: Rom): Uri {
        return if (!saveNextToRomFile() && getSaveFileDirectory() != null) {
            getSaveFileDirectory()!!
        } else {
            if (rom.parentTreeUri != null) {
                getRomParentDirectory(rom)
            } else {
                // The ROM's folder is unknown, so the save goes to an app folder
                val externalFilesDir = context.getExternalFilesDir(null)
                val saveFileDirectory = File(externalFilesDir, "saves")
                if (!saveFileDirectory.isDirectory && !saveFileDirectory.mkdirs()) {
                    throw Exception("Could not create internal save directory")
                }

                Uri.fromFile(saveFileDirectory)
            }
        }
    }

    override fun isSaveBackupOnGameStartEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.SAVE_BACKUP_ON_GAME_START, true)
    }

    override fun isSaveBackupOnStateLoadEnabled(): Boolean {
        return preferences.getBoolean(PreferenceKeys.SAVE_BACKUP_ON_STATE_LOAD, true)
    }

    override fun getSaveBackupsToKeep(): Int {
        return SaveBackupNames.parseKeepCount(preferences.getString(PreferenceKeys.SAVE_BACKUPS_TO_KEEP, "10"))
    }

    override fun getSaveStateLocation(rom: Rom): SaveStateLocation {
        return enumPreference("save_state_location", SaveStateLocation.SAVE_DIR)
    }

    override fun getSaveStateDirectory(rom: Rom): Uri? {
        val saveStateLocation = getSaveStateLocation(rom)

        return when (saveStateLocation) {
            SaveStateLocation.SAVE_DIR -> getSaveFileDirectory(rom)
            SaveStateLocation.ROM_DIR -> getRomParentDirectory(rom)
            SaveStateLocation.INTERNAL_DIR -> {
                val saveStateDir = File(context.getExternalFilesDir(null), "savestates")
                if (!saveStateDir.isDirectory) {
                    saveStateDir.mkdirs()
                }
                DocumentFile.fromFile(saveStateDir).uri
            }
        }
    }

    private fun getRomParentDirectory(rom: Rom): Uri {
        return rom.parentTreeUri?.let {
            uriHandler.getUriTreeDocument(rom.parentTreeUri)?.uri
        } ?: throw Exception("Could not determine ROMs parent document")
    }

    override fun getControllerConfiguration(): ControllerConfiguration {
        return controllerConfiguration.value
    }

    override fun observeControllerConfiguration(): StateFlow<ControllerConfiguration> {
        return controllerConfiguration
    }

    override fun getSelectedLayoutId(system: RomSystem): UUID {
        val id = preferences.getString(selectedLayoutIdKey(system), null)
        return id?.let { UUID.fromString(it) } ?: LayoutConfiguration.defaultId(system)
    }

    private fun selectedLayoutIdKey(system: RomSystem): String {
        return when (system) {
            RomSystem.DS -> "input_layout_id"
            RomSystem.GBA -> "gba_layout_id"
        }
    }

    override fun getSoftInputBehaviour(): Flow<SoftInputBehaviour> {
        return getOrCreatePreferenceSharedFlow("soft_input_behaviour") {
            val preference = preferences.getString("soft_input_behaviour", "hide_system_buttons_when_controller_connected")

            when (preference) {
                "always_visible" -> SoftInputBehaviour.ALWAYS_VISIBLE
                "hide_system_buttons_when_controller_connected" -> SoftInputBehaviour.HIDE_SYSTEM_BUTTONS_WHEN_CONTROLLERS_CONNECTED
                "hide_mapped_buttons_when_controller_connected" -> SoftInputBehaviour.HIDE_ALL_BUTTONS_ASSIGNED_TO_CONNECTED_CONTROLLERS
                "always_invisible" -> SoftInputBehaviour.ALWAYS_INVISIBLE
                else -> SoftInputBehaviour.HIDE_SYSTEM_BUTTONS_WHEN_CONTROLLERS_CONNECTED
            }
        }
    }

    override fun getControllerStyle(): Flow<ControllerStyle> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.INPUT_CONTROLLER_STYLE) {
            ControllerStyle.fromPreferenceValue(preferences.getString(PreferenceKeys.INPUT_CONTROLLER_STYLE, null))
        }
    }

    override fun isTouchHapticFeedbackEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow("input_touch_haptic_feedback_enabled") {
            preferences.getBoolean("input_touch_haptic_feedback_enabled", true)
        }
    }

    override fun getTouchHapticFeedbackStrength(): Int {
        val strength = preferences.getInt("input_touch_haptic_feedback_strength", 30)
        return strength.coerceIn(1, 100)
    }

    override fun getSoftInputOpacity(): Flow<Int> {
        return getOrCreatePreferenceSharedFlow("input_opacity") {
            preferences.getInt("input_opacity", 50)
        }
    }

    override fun isRetroAchievementsRichPresenceEnabled(): Boolean {
        return preferences.getBoolean("ra_rich_presence", true)
    }

    override fun isRetroAchievementsHardcoreEnabled(): Boolean {
        return preferences.getBoolean("ra_hardcore_enabled", false)
    }

    override fun areRetroAchievementsActiveChallengeIndicatorsEnabled(): Boolean {
        return preferences.getBoolean("ra_active_challenge_indicators", true)
    }

    override fun areRetroAchievementsProgressIndicatorsEnabled(): Boolean {
        return preferences.getBoolean("ra_progress_indicators", true)
    }

    override fun areRetroAchievementsLeaderboardIndicatorsEnabled(): Boolean {
        return preferences.getBoolean("ra_leaderboard_indicators", true)
    }

    override fun getCoverDownloadAnswer(): Boolean? {
        return when {
            preferences.contains(PreferenceKeys.DOWNLOAD_COVERS) -> preferences.getBoolean(PreferenceKeys.DOWNLOAD_COVERS, false)
            // An old "on" is no answer, since opening its settings screen stored it
            !preferences.getBoolean(PreferenceKeys.LIBRETRO_METADATA_ENABLED, true) -> false
            else -> null
        }
    }

    override fun observeCoverDownloadAnswer(): Flow<Boolean?> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.DOWNLOAD_COVERS) {
            getCoverDownloadAnswer()
        }
    }

    override fun setCoverDownloadAnswer(isYes: Boolean) {
        preferences.edit {
            putBoolean(PreferenceKeys.DOWNLOAD_COVERS, isYes)
        }
    }

    override fun areCheatsEnabled(): Boolean {
        return preferences.getBoolean("cheats_enabled", false)
    }

    override fun observeRomSearchDirectories(): Flow<Array<Uri>> {
        return getOrCreatePreferenceSharedFlow("rom_search_dirs") {
            getRomSearchDirectories()
        }
    }

    override fun observeSelectedLayoutId(system: RomSystem): Flow<UUID> {
        return getOrCreatePreferenceSharedFlow(selectedLayoutIdKey(system)) {
            getSelectedLayoutId(system)
        }
    }

    override fun observeDSiCameraSource(): Flow<DSiCameraSourceType> {
        return getOrCreatePreferenceSharedFlow("dsi_camera_source") {
            getDSiCameraSource()
        }
    }

    override fun observeDSiCameraStaticImage(): Flow<Uri?> {
        return getOrCreatePreferenceSharedFlow("dsi_camera_static_image") {
            getDSiCameraStaticImage()
        }
    }

    override fun setDsBiosDirectory(directoryUri: Uri) {
        preferences.edit {
            putStringSet("bios_dir", setOf(directoryUri.toString()))
        }
    }

    override fun setDsiBiosDirectory(directoryUri: Uri) {
        preferences.edit {
            putStringSet("dsi_bios_dir", setOf(directoryUri.toString()))
        }
    }

    override fun addRomSearchDirectory(directoryUri: Uri) {
        preferences.edit {
            putStringSet("rom_search_dirs", setOf(directoryUri.toString()))
        }
    }

    @OptIn(ExperimentalSerializationApi::class)
    override fun setControllerConfiguration(controllerConfiguration: ControllerConfiguration) {
        this.controllerConfiguration.value = controllerConfiguration

        try {
            val configFile = File(context.filesDir, CONTROLLER_FILE)
            val dto = ControllerConfigurationDto.fromControllerConfiguration(controllerConfiguration)
            // A killed write must not leave a damaged file, which would load as the default mapping and be saved over
            writeFileAtomically(configFile) {
                json.encodeToStream(dto, it)
                true
            }
        } catch (e: Exception) {
            Log.w(TAG, "Failed to save controller configuration", e)
        }
    }

    override fun setRomSortingMode(sortingMode: SortingMode) {
        preferences.edit {
            putString("rom_sorting_mode", sortingMode.toString().lowercase())
        }
    }

    override fun setRomSortingOrder(sortingOrder: SortingOrder) {
        preferences.edit {
            putString("rom_sorting_order", sortingOrder.toString().lowercase())
        }
    }

    override fun setRomListViewMode(viewMode: RomListViewMode) {
        preferences.edit {
            putString(PreferenceKeys.ROM_LIST_VIEW_MODE, viewMode.toString().lowercase())
        }
    }

    override fun setSelectedLayoutId(system: RomSystem, layoutId: UUID) {
        preferences.edit {
            putString(selectedLayoutIdKey(system), layoutId.toString())
        }
    }

    override fun setPerformanceOverlayEnabled(enabled: Boolean) {
        preferences.edit {
            putBoolean(PreferenceKeys.PERF_OVERLAY_ENABLED, enabled)
        }
    }

    override fun observeTheme(): Flow<Theme> {
        return getOrCreatePreferenceSharedFlow("theme") {
            getTheme()
        }
    }

    override fun observeTerminalStyle(): Flow<TerminalStyle> {
        val changes = listOf(PreferenceKeys.TERMINAL_ACCENT, PreferenceKeys.TERMINAL_EFFECTS, PreferenceKeys.TERMINAL_CRESTS, "theme")
            .map { getOrCreatePreferenceSharedFlow(it) {} }
        return combine(changes) { getTerminalStyle() }
    }

    override fun observeDualScreenLayoutEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.DUAL_SCREEN_LAYOUT) {
            isDualScreenLayoutEnabled()
        }
    }

    override fun observeDebugLogEnabled(): Flow<Boolean> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.ENABLE_DEBUG_LOG) {
            isDebugLogEnabled()
        }
    }

    override fun observeRomListViewMode(): Flow<RomListViewMode> {
        return getOrCreatePreferenceSharedFlow(PreferenceKeys.ROM_LIST_VIEW_MODE) {
            getRomListViewMode()
        }
    }

    /** The stored entry of [key], or [default] when it's missing or a value from a restored backup or another build that this one doesn't know. */
    private inline fun <reified T : Enum<T>> enumPreference(key: String, default: T): T {
        return enumValueOfIgnoreCaseOrNull<T>(preferences.getString(key, null)) ?: default
    }

    private fun <T> getOrCreatePreferenceSharedFlow(preference: String, mapper: () -> T): Flow<T> {
        val preferenceFlow = preferenceSharedFlows.getOrPut(preference) {
            MutableSharedFlow<Unit>(replay = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST).apply {
                // Immediately trigger an event to load the initial value
                tryEmit(Unit)
            }
        }

        return preferenceFlow.map { mapper() }
    }

    override fun onSharedPreferenceChanged(sharedPreferences: SharedPreferences, key: String?) {
        preferenceSharedFlows[key]?.tryEmit(Unit)
    }

    override fun observeRenderConfiguration(): Flow<RendererConfiguration> {
        return renderConfigurationFlow
    }
}

// The look settings of a RendererConfiguration, grouped for combine()
private data class LookSettings(
    val filtering: VideoFiltering,
    val deband: Boolean,
    val dsScreenColors: Boolean,
    val gbaScreenColors: Boolean,
    val screenShadow: Boolean,
)

// Extras of a RendererConfiguration, grouped for combine()
private data class GpuExtras(
    val hiresCapture: Boolean,
    val filter2d: Boolean,
    val edgeMarking: Boolean,
    val sharperRotated2d: Boolean,
    val preciseDepth: Boolean,
    val glSeams: Boolean,
)
