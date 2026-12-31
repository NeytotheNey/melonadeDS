package me.magnum.melonds.domain.repositories

import android.net.Uri
import java.util.UUID
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.StateFlow
import me.magnum.melonds.domain.model.*
import me.magnum.melonds.domain.model.camera.DSiCameraSourceType
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.rewind.RewindWindowPosition
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.Theme

interface SettingsRepository {
    /** Throws when a DS BIOS folder the settings need is not set, unless [isDsBiosRequired] is false (a GBA game needs none). */
    suspend fun getEmulatorConfiguration(isDsBiosRequired: Boolean = true): EmulatorConfiguration

    fun getTheme(): Theme
    fun getTerminalStyle(): TerminalStyle
    fun getAppIcon(): AppIcon
    fun isDualScreenLayoutEnabled(): Boolean
    fun getGbaGameScreen(): GbaGameScreen
    /** Whether a GBA game with a panel of its own shows it on a dual-screen handheld, in place of Rind or a companion app. */
    fun areGamePanelsEnabled(): Boolean
    /** The package of the app that changes places with a GBA game, or null for none or the mascot. */
    fun getCompanionApp(): String?
    /** Whether Rind idles beside a GBA game on a dual-screen handheld, in place of a companion app. */
    fun isMascotCompanion(): Boolean
    /** Whether Rind idles on a foldable's cover screen while a game runs on the inner one. */
    fun isCoverMascotEnabled(): Boolean
    fun getFastForwardSpeedMultiplier(): Float
    fun getAdaptive3DMode(): Int
    fun isDynamicResEnabled(): Boolean
    fun isRewindEnabled(): Boolean
    fun getRewindWindowPosition(): RewindWindowPosition
    fun isSustainedPerformanceModeEnabled(): Boolean
    fun isFramePacingVsyncEnabled(): Boolean
    fun isFramePacingLock60HzEnabled(): Boolean
    fun isFramePacingBufferEnabled(): Boolean
    fun isFramePacingSmooth30FpsEnabled(): Boolean
    fun isPerformanceLoggingEnabled(): Boolean
    fun getPerformanceLogDirectory(): Uri?
    fun isDebugLogEnabled(): Boolean
    // The raw text of the debug-only "Debug switches" setting (see DebugSwitches)
    fun getDebugSwitches(): String

    fun getRomSearchDirectories(): Array<Uri>
    fun clearRomSearchDirectories()
    fun getRomIconFiltering(): RomIconFiltering
    fun getRomCacheMaxSize(): SizeUnit

    fun getDefaultConsoleType(): ConsoleType
    fun getFirmwareConfiguration(): FirmwareConfiguration
    /** The IP address typed last to join a multiplayer game, empty before the first one. */
    fun getMultiplayerAddress(): String
    fun setMultiplayerAddress(address: String)
    fun useCustomBios(): Boolean
    fun getDsBiosDirectory(): Uri?
    fun getDsiBiosDirectory(): Uri?
    fun showBootScreen(): Boolean
    fun isJitEnabled(): Boolean

    fun getVideoRenderer(): Flow<VideoRenderer>
    fun getVideoInternalResolutionScaling(): Flow<Int>
    fun getVideoFiltering(): Flow<VideoFiltering>
    fun isDsScreenColorsEnabled(): Flow<Boolean>
    fun isGbaScreenColorsEnabled(): Flow<Boolean>
    fun isDebandEnabled(): Flow<Boolean>
    fun isScreenShadowEnabled(): Flow<Boolean>
    fun isThreadedRenderingEnabled(): Flow<Boolean>
    fun isThreaded2dRenderingEnabled(): Flow<Boolean>
    fun isHiresCaptureEnabled(): Flow<Boolean>
    fun isEdgeMarkingEnabled(): Flow<Boolean>
    fun isFilter2dEnabled(): Flow<Boolean>
    fun isSharperRotated2dEnabled(): Flow<Boolean>
    fun isPreciseDepthEnabled(): Flow<Boolean>
    fun isGlSeamsEnabled(): Flow<Boolean>
    // The widescreen ratio games with no choice of their own start at, or null for off
    fun getDefaultWidescreenAspect(): Flow<WidescreenAspect?>
    fun getPerformanceOverlaySettings(): PerformanceOverlaySettings
    fun showStatusBar(): Boolean
    fun getDSiCameraSource(): DSiCameraSourceType
    fun getDSiCameraStaticImage(): Uri?

    fun isSoundEnabled(): Boolean
    fun shouldMuteFastForwardAudio(): Boolean
    fun getAudioLatency(): AudioLatency
    fun getMicSource(): MicSource

    fun getRomSortingMode(): SortingMode
    fun getRomSortingOrder(): SortingOrder
    fun getRomListViewMode(): RomListViewMode
    fun saveNextToRomFile(): Boolean
    fun getSaveFileDirectory(): Uri?
    fun getSaveFileDirectory(rom: Rom): Uri
    fun getSaveStateLocation(rom: Rom): SaveStateLocation
    fun getSaveStateDirectory(rom: Rom): Uri?
    fun isSaveBackupOnGameStartEnabled(): Boolean
    fun isSaveBackupOnStateLoadEnabled(): Boolean
    fun getSaveBackupsToKeep(): Int

    fun getControllerConfiguration(): ControllerConfiguration
    fun observeControllerConfiguration(): StateFlow<ControllerConfiguration>
    fun getSelectedLayoutId(system: RomSystem): UUID
    fun getSoftInputBehaviour(): Flow<SoftInputBehaviour>
    fun getControllerStyle(): Flow<ControllerStyle>
    fun isTouchHapticFeedbackEnabled(): Flow<Boolean>
    fun getTouchHapticFeedbackStrength(): Int
    fun getSoftInputOpacity(): Flow<Int>

    fun isRetroAchievementsRichPresenceEnabled(): Boolean
    fun isRetroAchievementsHardcoreEnabled(): Boolean
    fun areRetroAchievementsActiveChallengeIndicatorsEnabled(): Boolean
    fun areRetroAchievementsProgressIndicatorsEnabled(): Boolean
    fun areRetroAchievementsLeaderboardIndicatorsEnabled(): Boolean
    /** Whether covers and game details may be downloaded; null until the player answered, and only true allows a request. */
    fun getCoverDownloadAnswer(): Boolean?
    fun observeCoverDownloadAnswer(): Flow<Boolean?>
    fun setCoverDownloadAnswer(isYes: Boolean)

    fun areCheatsEnabled(): Boolean

    fun observeTheme(): Flow<Theme>
    fun observeTerminalStyle(): Flow<TerminalStyle>
    fun observeDualScreenLayoutEnabled(): Flow<Boolean>
    fun observeDebugLogEnabled(): Flow<Boolean>
    fun observeRomListViewMode(): Flow<RomListViewMode>
    fun observeRomSearchDirectories(): Flow<Array<Uri>>
    fun observeSelectedLayoutId(system: RomSystem): Flow<UUID>
    fun observeDSiCameraSource(): Flow<DSiCameraSourceType>
    fun observeDSiCameraStaticImage(): Flow<Uri?>

    fun setDsBiosDirectory(directoryUri: Uri)
    fun setDsiBiosDirectory(directoryUri: Uri)
    fun addRomSearchDirectory(directoryUri: Uri)
    fun setControllerConfiguration(controllerConfiguration: ControllerConfiguration)
    fun setRomSortingMode(sortingMode: SortingMode)
    fun setRomSortingOrder(sortingOrder: SortingOrder)
    fun setRomListViewMode(viewMode: RomListViewMode)
    fun setSelectedLayoutId(system: RomSystem, layoutId: UUID)
    fun setPerformanceOverlayEnabled(enabled: Boolean)

    fun observeRenderConfiguration(): Flow<RendererConfiguration>
}
