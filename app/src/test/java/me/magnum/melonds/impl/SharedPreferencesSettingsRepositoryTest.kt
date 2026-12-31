package me.magnum.melonds.impl

import android.content.ContextWrapper
import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.impl.uridelegates.ChildDocument
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.domain.model.AppIcon
import me.magnum.melonds.domain.model.AudioLatency
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.MicSource
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.camera.DSiCameraSourceType
import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.domain.model.Theme
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.GbaGameScreen
import me.magnum.melonds.domain.model.PerformanceMonitor
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.TerminalEffects
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.backup.SettingsBackupFormat
import me.magnum.melonds.impl.input.ControllerConfigurationFactory
import me.magnum.melonds.impl.system.CompanionApps
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.util.UUID

class SharedPreferencesSettingsRepositoryTest {

    // Gradle runs unit tests from the module directory; the fallback is for a runner started from the project root
    private val moduleDir = listOf(File("."), File("app")).first { File(it, "src/main/res/xml").isDirectory }

    private val scope = CoroutineScope(Dispatchers.Unconfined)

    @After
    fun tearDown() {
        scope.cancel()
    }

    private fun repository(preferences: FakeSharedPreferences): SharedPreferencesSettingsRepository {
        val uriHandler = object : UriHandler {
            override fun fileExists(uri: Uri) = false
            override fun createFileDocument(uri: Uri): DocumentFile? = null
            override fun getUriDocument(uri: Uri): DocumentFile? = null
            override fun getUriTreeDocument(uri: Uri): DocumentFile? = null
            override fun listChildren(directoryUri: Uri): List<ChildDocument>? = null
        }
        val controllerConfigurationFactory = object : ControllerConfigurationFactory {
            override fun buildDefaultControllerConfiguration(): ControllerConfiguration = throw AssertionError("Not used")
        }
        return SharedPreferencesSettingsRepository(ContextWrapper(null), preferences, controllerConfigurationFactory, Json, uriHandler, scope)
    }

    @Test
    fun theGbaGameScreenIsTheTopOneUnlessBottomIsStored() {
        assertEquals(GbaGameScreen.TOP, repository(FakeSharedPreferences(emptyMap())).getGbaGameScreen())
        assertEquals(GbaGameScreen.TOP, repository(FakeSharedPreferences(mapOf(PreferenceKeys.GBA_GAME_SCREEN to "top"))).getGbaGameScreen())
        assertEquals(GbaGameScreen.BOTTOM, repository(FakeSharedPreferences(mapOf(PreferenceKeys.GBA_GAME_SCREEN to "bottom"))).getGbaGameScreen())
        // The values of an older build
        assertEquals(GbaGameScreen.TOP, repository(FakeSharedPreferences(mapOf(PreferenceKeys.GBA_GAME_SCREEN to "main"))).getGbaGameScreen())
        assertEquals(GbaGameScreen.TOP, repository(FakeSharedPreferences(mapOf(PreferenceKeys.GBA_GAME_SCREEN to "second"))).getGbaGameScreen())
    }

    @Test
    fun theCompanionAppIsNoneUnlessAPackageIsStored() {
        assertEquals(null, repository(FakeSharedPreferences(emptyMap())).getCompanionApp())
        assertEquals(null, repository(FakeSharedPreferences(mapOf(PreferenceKeys.COMPANION_APP to ""))).getCompanionApp())
        assertEquals("com.example.dex", repository(FakeSharedPreferences(mapOf(PreferenceKeys.COMPANION_APP to "com.example.dex"))).getCompanionApp())
    }

    @Test
    fun gamePanelsAreOffUnlessSwitchedOn() {
        assertEquals(false, repository(FakeSharedPreferences(emptyMap())).areGamePanelsEnabled())
        // Rind as the companion, who showed them before they had a switch, does not switch them on
        assertEquals(false, repository(FakeSharedPreferences(mapOf(PreferenceKeys.COMPANION_APP to CompanionApps.MASCOT))).areGamePanelsEnabled())
        assertEquals(true, repository(FakeSharedPreferences(mapOf(PreferenceKeys.GAME_PANELS to true))).areGamePanelsEnabled())
    }

    @Test
    fun rindAsTheCompanionIsNeverAPackage() {
        val withRind = repository(FakeSharedPreferences(mapOf(PreferenceKeys.COMPANION_APP to CompanionApps.MASCOT)))
        assertEquals(true, withRind.isMascotCompanion())
        assertEquals(null, withRind.getCompanionApp())
        assertEquals(false, repository(FakeSharedPreferences(emptyMap())).isMascotCompanion())
        assertEquals(false, repository(FakeSharedPreferences(mapOf(PreferenceKeys.COMPANION_APP to "com.example.dex"))).isMascotCompanion())
    }

    @Test
    fun rindIsOffTheCoverScreenUnlessSwitchedOn() {
        assertEquals(false, repository(FakeSharedPreferences(emptyMap())).isCoverMascotEnabled())
        assertEquals(true, repository(FakeSharedPreferences(mapOf(PreferenceKeys.COVER_MASCOT to true))).isCoverMascotEnabled())
    }

    @Test
    fun theTerminalStyleHasItsDefaultsUnlessKnownValuesAreStored() {
        assertEquals(TerminalStyle(TerminalAccent.MELON, TerminalEffects.FULL, crests = true), repository(FakeSharedPreferences(emptyMap())).getTerminalStyle())

        val stored = mapOf(PreferenceKeys.TERMINAL_ACCENT to "cyan", PreferenceKeys.TERMINAL_EFFECTS to "low", PreferenceKeys.TERMINAL_CRESTS to false)
        assertEquals(TerminalStyle(TerminalAccent.CYAN, TerminalEffects.LOW, crests = false), repository(FakeSharedPreferences(stored)).getTerminalStyle())

        val unknown = mapOf(PreferenceKeys.TERMINAL_ACCENT to "green", PreferenceKeys.TERMINAL_EFFECTS to "some")
        assertEquals(TerminalStyle(), repository(FakeSharedPreferences(unknown)).getTerminalStyle())
    }

    @Test
    fun theAppIconIsMelonUnlessAKnownOneIsStored() {
        assertEquals(AppIcon.MELON, repository(FakeSharedPreferences(emptyMap())).getAppIcon())
        assertEquals(AppIcon.BLACK, repository(FakeSharedPreferences(mapOf(PreferenceKeys.APP_ICON to "black"))).getAppIcon())
        assertEquals(AppIcon.MELON, repository(FakeSharedPreferences(mapOf(PreferenceKeys.APP_ICON to "green"))).getAppIcon())
    }

    private fun coverDownloadAnswer(vararg stored: Pair<String, Any>) = repository(FakeSharedPreferences(mapOf(*stored))).getCoverDownloadAnswer()

    @Test
    fun onlyAStoredAnswerAllowsCoverDownloads() {
        assertNull(coverDownloadAnswer())
        assertEquals(true, coverDownloadAnswer(PreferenceKeys.DOWNLOAD_COVERS to true))
        assertEquals(false, coverDownloadAnswer(PreferenceKeys.DOWNLOAD_COVERS to false))
    }

    // Opening the old settings screen stored its "on" by itself, so only an "off" was the player's choice
    @Test
    fun theOldLibretroSettingCountsOnlyWhenItIsOff() {
        assertNull(coverDownloadAnswer(PreferenceKeys.LIBRETRO_METADATA_ENABLED to true))
        assertEquals(false, coverDownloadAnswer(PreferenceKeys.LIBRETRO_METADATA_ENABLED to false))
    }

    @Test
    fun theNewCoverDownloadAnswerWinsOverTheOldSetting() {
        assertEquals(true, coverDownloadAnswer(PreferenceKeys.LIBRETRO_METADATA_ENABLED to false, PreferenceKeys.DOWNLOAD_COVERS to true))
        assertEquals(false, coverDownloadAnswer(PreferenceKeys.LIBRETRO_METADATA_ENABLED to true, PreferenceKeys.DOWNLOAD_COVERS to false))
    }

    @Test
    fun theCoverDownloadAnswerIsObservedFromTheStart() {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.LIBRETRO_METADATA_ENABLED to false))
        val repository = repository(preferences)
        val seen = mutableListOf<Boolean?>()
        val collection = scope.launch { repository.observeCoverDownloadAnswer().collect(seen::add) }

        repository.setCoverDownloadAnswer(true)
        repository.onSharedPreferenceChanged(preferences, PreferenceKeys.DOWNLOAD_COVERS)
        collection.cancel()

        assertEquals(listOf(false, true), seen)
        // Only read, so an older version of the app still finds it
        assertEquals(false, preferences.all[PreferenceKeys.LIBRETRO_METADATA_ENABLED])
    }

    // PendingSettingsRestoreTest checks that a restore puts back what is not in this list
    @Test
    fun aBackupCarriesTheCoverDownloadAnswer() {
        assertFalse(PreferenceKeys.DOWNLOAD_COVERS in SettingsBackupFormat.KEPT_PREF_KEYS)
        assertFalse(PreferenceKeys.LIBRETRO_METADATA_ENABLED in SettingsBackupFormat.KEPT_PREF_KEYS)
    }

    @Test
    fun aChangeOfAnyTerminalSettingIsObserved() = runBlocking {
        val preferences = FakeSharedPreferences()
        val repository = repository(preferences)
        val seen = mutableListOf<TerminalStyle>()
        val collection = scope.launch { repository.observeTerminalStyle().collect(seen::add) }

        preferences.edit().putString(PreferenceKeys.TERMINAL_ACCENT, "pink").apply()
        repository.onSharedPreferenceChanged(preferences, PreferenceKeys.TERMINAL_ACCENT)
        preferences.edit().putString(PreferenceKeys.TERMINAL_EFFECTS, "off").apply()
        repository.onSharedPreferenceChanged(preferences, PreferenceKeys.TERMINAL_EFFECTS)
        preferences.edit().putBoolean(PreferenceKeys.TERMINAL_CRESTS, false).apply()
        repository.onSharedPreferenceChanged(preferences, PreferenceKeys.TERMINAL_CRESTS)
        preferences.edit().putString("theme", "manila").apply()
        repository.onSharedPreferenceChanged(preferences, "theme")
        collection.cancel()

        val pink = TerminalStyle(accent = TerminalAccent.PINK)
        val still = pink.copy(effects = TerminalEffects.OFF)
        val plain = still.copy(crests = false)
        assertEquals(listOf(TerminalStyle(), pink, still, plain, plain.copy(manila = true)), seen)
    }

    // "Smooth gradients" (compute's dithering) was merged into deband: an old "on" with Compute turns deband on, once, and the old key goes
    @Test
    fun colorDitheringOnWithComputeTurnsDebandOn() {
        val preferences = FakeSharedPreferences(
            mapOf("video_renderer" to "compute", PreferenceKeys.VIDEO_COLOR_DITHERING to true, PreferenceKeys.VIDEO_DEBAND to false)
        )
        repository(preferences)

        assertTrue(preferences.getBoolean(PreferenceKeys.VIDEO_DEBAND, false))
        assertFalse(preferences.contains(PreferenceKeys.VIDEO_COLOR_DITHERING))
    }

    // Dithering did nothing on the other renderers, so their deband stays as it was; the old key still goes
    @Test
    fun colorDitheringOnWithOtherRenderersLeavesDebandAlone() {
        val openGl = FakeSharedPreferences(
            mapOf("video_renderer" to "opengl", PreferenceKeys.VIDEO_COLOR_DITHERING to true, PreferenceKeys.VIDEO_DEBAND to false)
        )
        repository(openGl)
        assertFalse(openGl.getBoolean(PreferenceKeys.VIDEO_DEBAND, true))
        assertFalse(openGl.contains(PreferenceKeys.VIDEO_COLOR_DITHERING))

        // No renderer stored is software, the default
        val noRenderer = FakeSharedPreferences(mapOf(PreferenceKeys.VIDEO_COLOR_DITHERING to true))
        repository(noRenderer)
        assertFalse(noRenderer.contains(PreferenceKeys.VIDEO_DEBAND))
        assertFalse(noRenderer.contains(PreferenceKeys.VIDEO_COLOR_DITHERING))
    }

    @Test
    fun colorDitheringOffLeavesDebandAlone() {
        val off = FakeSharedPreferences(mapOf(PreferenceKeys.VIDEO_COLOR_DITHERING to false, PreferenceKeys.VIDEO_DEBAND to false))
        repository(off)
        assertFalse(off.getBoolean(PreferenceKeys.VIDEO_DEBAND, false))
        assertFalse(off.contains(PreferenceKeys.VIDEO_COLOR_DITHERING))

        val debandOn = FakeSharedPreferences(mapOf(PreferenceKeys.VIDEO_COLOR_DITHERING to false, PreferenceKeys.VIDEO_DEBAND to true))
        repository(debandOn)
        assertTrue(debandOn.getBoolean(PreferenceKeys.VIDEO_DEBAND, false))

        val never = FakeSharedPreferences()
        repository(never)
        assertFalse(never.contains(PreferenceKeys.VIDEO_DEBAND))
    }

    @Test
    fun smooth30FpsIsOffByDefault() {
        assertFalse(repository(FakeSharedPreferences()).isFramePacingSmooth30FpsEnabled())
    }

    @Test
    fun smooth30FpsFollowsThePreference() {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.FRAME_PACING_SMOOTH_30FPS to true))

        assertTrue(repository(preferences).isFramePacingSmooth30FpsEnabled())
    }

    // getEmulatorConfiguration() fails on the JVM (no SUPPORTED_64_BIT_ABIS), so this reads the source native code looks up by name
    @Test
    fun smooth30FpsIsPassedToTheEmulatorConfigurationAndNativeCode() {
        val repositorySource = File(moduleDir, "src/main/java/me/magnum/melonds/impl/SharedPreferencesSettingsRepository.kt").readText()
        val nativeSource = File(moduleDir, "src/main/cpp/MelonDSAndroidConfiguration.cpp").readText()

        assertTrue(repositorySource.contains("framePacingSmooth30FpsEnabled = isFramePacingSmooth30FpsEnabled()"))
        assertTrue(nativeSource.contains("\"framePacingSmooth30FpsEnabled\""))
    }

    @Test
    fun adaptive3DIsOffByDefault() {
        assertEquals(0, repository(FakeSharedPreferences()).getAdaptive3DMode())
    }

    @Test
    fun adaptive3DFollowsThePreference() {
        for (mode in 0..3) {
            val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.ADAPTIVE_3D to mode.toString()))
            assertEquals(mode, repository(preferences).getAdaptive3DMode())
        }
    }

    // A value no list entry has (a restored backup, a hand-edited file) is off
    @Test
    fun adaptive3DOutOfRangeIsOff() {
        for (value in listOf("-1", "4", "auto", "")) {
            val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.ADAPTIVE_3D to value))
            assertEquals(0, repository(preferences).getAdaptive3DMode())
        }
    }

    // A value no list entry has (a restored backup, a hand-edited file) is off, like the default
    @Test
    fun widescreenDefaultFollowsThePreference() = runBlocking {
        assertEquals(null, repository(FakeSharedPreferences()).getDefaultWidescreenAspect().first())
        for (aspect in WidescreenAspect.entries) {
            val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.WIDESCREEN_DEFAULT to aspect.key))
            assertEquals(aspect, repository(preferences).getDefaultWidescreenAspect().first())
        }
        for (value in listOf("off", "4:3", "")) {
            val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.WIDESCREEN_DEFAULT to value))
            assertEquals(null, repository(preferences).getDefaultWidescreenAspect().first())
        }
    }

    // Like smooth30FpsIsPassedToTheEmulatorConfigurationAndNativeCode: a wrong field name would crash at game start
    @Test
    fun adaptive3DIsPassedToTheEmulatorConfigurationAndNativeCode() {
        val repositorySource = File(moduleDir, "src/main/java/me/magnum/melonds/impl/SharedPreferencesSettingsRepository.kt").readText()
        val nativeSource = File(moduleDir, "src/main/cpp/MelonDSAndroidConfiguration.cpp").readText()

        assertTrue(repositorySource.contains("adaptive3DMode = getAdaptive3DMode()"))
        assertTrue(nativeSource.contains("\"adaptive3DMode\", \"I\""))
    }

    @Test
    fun dynamicResIsOffByDefault() {
        assertFalse(repository(FakeSharedPreferences()).isDynamicResEnabled())
    }

    // The setting is hidden until the feature is finished, so a value an older build stored under its key must not turn it on
    @Test
    fun dynamicResStaysOffWithAStoredValue() {
        val preferences = FakeSharedPreferences(mapOf("dynamic_res" to true))
        assertFalse(repository(preferences).isDynamicResEnabled())
    }

    // Like adaptive3DIsPassedToTheEmulatorConfigurationAndNativeCode: a wrong field name would crash at game start
    @Test
    fun dynamicResIsPassedToTheEmulatorConfigurationAndNativeCode() {
        val repositorySource = File(moduleDir, "src/main/java/me/magnum/melonds/impl/SharedPreferencesSettingsRepository.kt").readText()
        val nativeSource = File(moduleDir, "src/main/cpp/MelonDSAndroidConfiguration.cpp").readText()

        assertTrue(repositorySource.contains("dynamicResEnabled = isDynamicResEnabled()"))
        assertTrue(nativeSource.contains("\"dynamicResEnabled\", \"Z\""))
    }

    @Test
    fun glSeamsIsOffByDefault() = runBlocking {
        assertFalse(repository(FakeSharedPreferences()).isGlSeamsEnabled().first())
    }

    @Test
    fun glSeamsFollowsThePreference() = runBlocking {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.VIDEO_GL_SEAMS to true))

        assertTrue(repository(preferences).isGlSeamsEnabled().first())
    }

    // The native side reads it from RendererConfiguration by name, and a wrong name would crash at game start
    @Test
    fun glSeamsIsReadByNativeCode() {
        val nativeSource = File(moduleDir, "src/main/cpp/MelonDSAndroidConfiguration.cpp").readText()

        assertTrue(nativeSource.contains("\"glSeams\", \"Z\""))
    }

    // "DS screen colors" left the settings: an old "on" reads as off, and the stored value stays as it was
    @Test
    fun dsScreenColorsReadsAsOffAndKeepsTheStoredValue() = runBlocking {
        val preferences = FakeSharedPreferences(mapOf("video_ds_screen_colors" to true))

        assertFalse(repository(preferences).isDsScreenColorsEnabled().first())
        assertTrue(preferences.getBoolean("video_ds_screen_colors", false))
    }

    @Test
    fun gbaScreenColorsIsOffByDefault() = runBlocking {
        assertFalse(repository(FakeSharedPreferences()).isGbaScreenColorsEnabled().first())
        assertFalse(repository(FakeSharedPreferences()).observeRenderConfiguration().first().gbaScreenColors)
    }

    @Test
    fun gbaScreenColorsFollowsThePreference() = runBlocking {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.VIDEO_GBA_SCREEN_COLORS to true))

        assertTrue(repository(preferences).isGbaScreenColorsEnabled().first())
        val configuration = repository(preferences).observeRenderConfiguration().first()
        assertTrue(configuration.gbaScreenColors)
        assertFalse(configuration.dsScreenColors)
        assertFalse(configuration.screenShadow)
    }

    @Test
    fun performanceOverlayDefaults() {
        val settings = repository(FakeSharedPreferences()).getPerformanceOverlaySettings()

        assertFalse(settings.isEnabled)
        assertEquals(PerformanceOverlaySettings.Screen.TOP, settings.screen)
        assertEquals(PerformanceOverlaySettings.Corner.TOP_LEFT, settings.corner)
        assertEquals(PerformanceOverlaySettings.Look.MINIMAL, settings.look)
        assertEquals(PerformanceOverlaySettings.Layout.SINGLE_LINE, settings.layout)
        assertEquals(PerformanceOverlaySettings.TextSize.MEDIUM, settings.textSize)
        assertEquals(60, settings.opacityPercent)
        assertEquals(PerformanceMonitor.entries.toSet() - PerformanceMonitor.GPU_MEMORY, settings.monitors)
    }

    @Test
    fun performanceOverlayLookAndLayoutAreRead() {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.PERF_OVERLAY_LOOK to "full", PreferenceKeys.PERF_OVERLAY_LAYOUT to "stacked"))
        val settings = repository(preferences).getPerformanceOverlaySettings()

        assertEquals(PerformanceOverlaySettings.Look.FULL, settings.look)
        assertEquals(PerformanceOverlaySettings.Layout.STACKED, settings.layout)
    }

    // A shown FPS counter turns into the overlay with FPS only, in the nearest top-screen corner, once
    @Test
    fun shownFpsCounterTurnsIntoTheOverlay() {
        val corners = mapOf(
            "top_left" to PerformanceOverlaySettings.Corner.TOP_LEFT,
            "top_center" to PerformanceOverlaySettings.Corner.TOP_LEFT,
            "top_right" to PerformanceOverlaySettings.Corner.TOP_RIGHT,
            "bottom_left" to PerformanceOverlaySettings.Corner.BOTTOM_LEFT,
            "bottom_center" to PerformanceOverlaySettings.Corner.BOTTOM_LEFT,
            "bottom_right" to PerformanceOverlaySettings.Corner.BOTTOM_RIGHT,
        )
        corners.forEach { (position, corner) ->
            val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.FPS_COUNTER_POSITION to position, PreferenceKeys.PERF_OVERLAY_SCREEN to "bottom"))
            val settings = repository(preferences).getPerformanceOverlaySettings()

            assertTrue(settings.isEnabled)
            assertEquals(PerformanceOverlaySettings.Screen.TOP, settings.screen)
            assertEquals(corner, settings.corner)
            assertEquals(setOf(PerformanceMonitor.FPS), settings.monitors)
            assertFalse(preferences.contains(PreferenceKeys.FPS_COUNTER_POSITION))
        }
    }

    @Test
    fun hiddenFpsCounterLeavesTheOverlayOff() {
        val preferences = FakeSharedPreferences(mapOf(PreferenceKeys.FPS_COUNTER_POSITION to "hidden"))
        val settings = repository(preferences).getPerformanceOverlaySettings()

        assertFalse(settings.isEnabled)
        assertFalse(preferences.contains(PreferenceKeys.FPS_COUNTER_POSITION))
        assertFalse(preferences.contains(PreferenceKeys.PERF_OVERLAY_FPS))
    }

    @Test
    fun gbaLayoutIdDefaultsToTheGbaDefault() {
        val repository = repository(FakeSharedPreferences())

        assertEquals(LayoutConfiguration.DEFAULT_GBA_ID, repository.getSelectedLayoutId(RomSystem.GBA))
        assertEquals(LayoutConfiguration.DEFAULT_ID, repository.getSelectedLayoutId(RomSystem.DS))
    }

    @Test
    fun settingTheGbaLayoutIdLeavesTheDsOneAlone() {
        val dsId = UUID.randomUUID()
        val gbaId = UUID.randomUUID()
        val preferences = FakeSharedPreferences(mapOf("input_layout_id" to dsId.toString()))
        val repository = repository(preferences)

        repository.setSelectedLayoutId(RomSystem.GBA, gbaId)

        assertEquals(gbaId.toString(), preferences.getString("gba_layout_id", null))
        assertEquals(dsId.toString(), preferences.getString("input_layout_id", null))
        assertEquals(dsId, repository.getSelectedLayoutId(RomSystem.DS))
    }

    // A restored backup or another build can store a value this build doesn't know; reading it must not throw
    @Test
    fun unknownStoredValuesReadAsTheirDefaults() = runBlocking {
        val unknown = "from_a_newer_build"
        val keys = listOf(
            "theme", "rewind_window_position", "rom_icon_filtering", "console_type", "video_renderer", "video_filtering",
            "dsi_camera_source", "audio_latency", "mic_source", "rom_sorting_mode", "rom_sorting_order", "save_state_location",
            "fast_forward_speed_multiplier", "firmware_settings_language",
        )
        val repository = repository(FakeSharedPreferences(keys.associateWith { unknown }))

        assertEquals(Theme.SYSTEM, repository.getTheme())
        assertEquals(RewindWindowPosition.BOTTOM, repository.getRewindWindowPosition())
        assertEquals(RomIconFiltering.NONE, repository.getRomIconFiltering())
        assertEquals(ConsoleType.DS, repository.getDefaultConsoleType())
        assertEquals(VideoRenderer.SOFTWARE, repository.getVideoRenderer().first())
        assertEquals(VideoFiltering.NONE, repository.getVideoFiltering().first())
        assertEquals(DSiCameraSourceType.PHYSICAL_CAMERAS, repository.getDSiCameraSource())
        assertEquals(AudioLatency.MEDIUM, repository.getAudioLatency())
        assertEquals(MicSource.BLOW, repository.getMicSource())
        assertEquals(SortingMode.ALPHABETICALLY, repository.getRomSortingMode())
        assertEquals(SortingOrder.ASCENDING, repository.getRomSortingOrder())
        assertEquals(-1f, repository.getFastForwardSpeedMultiplier())
        assertEquals(1, repository.getFirmwareConfiguration().language)
    }

    @Test
    fun storedValuesReadInAnyCase() = runBlocking {
        val repository = repository(
            FakeSharedPreferences(mapOf("theme" to "dark", "video_renderer" to "COMPUTE", "console_type" to "dsi", "rom_sorting_order" to "descending"))
        )

        assertEquals(Theme.DARK, repository.getTheme())
        assertEquals(VideoRenderer.COMPUTE, repository.getVideoRenderer().first())
        assertEquals(ConsoleType.DSi, repository.getDefaultConsoleType())
        assertEquals(SortingOrder.DESCENDING, repository.getRomSortingOrder())
    }
}
