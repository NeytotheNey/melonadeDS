package me.magnum.melonds

import android.net.Uri
import me.magnum.melonds.common.camera.DSiCameraSource
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.EmulatorConfiguration
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.emulator.LuaScriptDataSnapshot
import me.magnum.melonds.domain.model.emulator.LuaScriptImage
import me.magnum.melonds.domain.model.emulator.LuaScriptModule
import me.magnum.melonds.domain.model.emulator.LuaScriptOptionValue
import me.magnum.melonds.domain.model.emulator.LuaScriptSetup
import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.retroachievements.RASimpleAchievement
import me.magnum.melonds.domain.model.retroachievements.RASimpleLeaderboard
import me.magnum.melonds.domain.model.retroachievements.RASimpleRuntimeAchievement
import me.magnum.melonds.domain.model.render.FrameRenderCallback
import me.magnum.melonds.domain.model.rewind.RewindSaveState
import me.magnum.melonds.domain.model.rewind.RewindWindow
import java.nio.ByteBuffer

object MelonEmulator {
    // The perf frame sample layout and the flags must match PERF_FRAME_* in PerfJNI.h and EmulatorThread.cpp and PERF_STATE_FLAG_* in MelonDSAndroidJNI.cpp (checked in init)
    const val PERF_FRAME_SAMPLE_FIELDS = 10
    const val PERF_FRAME_FLAG_FAST_FORWARD = 1L
    const val PERF_FRAME_FLAG_AFTER_PAUSE = 2L
    const val PERF_FRAME_FLAG_PACING_LOCKED = 4L
    const val PERF_FRAME_FLAG_AUDIO_BUFFER_FULL = 8L
    // Locked frames also store their refresh divisor (how many display refreshes each frame lasts) in these bits of the flags
    const val PERF_FRAME_PACING_DIVISOR_SHIFT = 8
    const val PERF_FRAME_PACING_DIVISOR_MASK = 0xFFL
    const val PERF_STATE_FLAG_PAUSED = 1
    const val PERF_STATE_FLAG_DS_SLEEP = 2
    const val PERF_STATE_FLAG_FAST_FORWARD = 4
    // The layout of getAudioDiagnosticsTotals() must match AudioDiagnostics::Total in AudioDiagnostics.h (checked in init)
    const val AUDIO_TOTAL_CALLBACKS = 0
    const val AUDIO_TOTAL_CALLBACK_FRAMES = 1
    const val AUDIO_TOTAL_UNDERRUN_CALLBACKS = 2
    const val AUDIO_TOTAL_SILENCE_FRAMES = 3
    const val AUDIO_TOTAL_MAX_CALLBACK_GAP_NS = 4
    const val AUDIO_TOTAL_MAX_CALLBACK_FRAMES = 5
    const val AUDIO_TOTAL_XRUNS = 6
    const val AUDIO_TOTAL_STREAM_OPENS = 7
    const val AUDIO_TOTAL_STREAM_ERRORS = 8
    const val AUDIO_TOTAL_FAST_FORWARD_UNDERRUN_CALLBACKS = 9
    const val AUDIO_TOTAL_FAST_FORWARD_SILENCE_FRAMES = 10
    // The AAudio buffer size now and when the stream opened (frames, -1 if there never was a stream), and how often it grew after an xrun
    const val AUDIO_TOTAL_BUFFER_SIZE = 11
    const val AUDIO_TOTAL_BUFFER_SIZE_AT_OPEN = 12
    const val AUDIO_TOTAL_BUFFER_GROWS = 13
    // Silence played while priming (after a start, or after the buffer ran dry), not counted as underruns, and how often it ran dry
    const val AUDIO_TOTAL_PRIME_WAIT_FRAMES = 14
    const val AUDIO_TOTAL_REPRIMES = 15
    // Trims the callback made when priming ended, and the frames they dropped
    const val AUDIO_TOTAL_PRIME_TRIMS = 16
    const val AUDIO_TOTAL_PRIME_TRIM_FRAMES = 17
    // The four priming counts since the emulation session's audio was set up, so including the startup prime before a capture began
    const val AUDIO_TOTAL_SESSION_PRIME_WAIT_FRAMES = 18
    const val AUDIO_TOTAL_SESSION_REPRIMES = 19
    const val AUDIO_TOTAL_SESSION_PRIME_TRIMS = 20
    const val AUDIO_TOTAL_SESSION_PRIME_TRIM_FRAMES = 21
    const val AUDIO_TOTAL_COUNT = 22
    const val AUDIO_MAX_STREAM_EVENTS = 32

    init {
        // The layouts above are mirrored by hand, so a mismatch fails here instead of producing garbled logs
        check(getPerformanceFrameSampleFieldCount() == PERF_FRAME_SAMPLE_FIELDS) { "PERF_FRAME_SAMPLE_FIELDS doesn't match PerfJNI.h" }
        check(getAudioDiagnosticsTotalCount() == AUDIO_TOTAL_COUNT) { "AUDIO_TOTAL_COUNT doesn't match AudioDiagnostics.h" }
    }

    enum class LoadResult(val isTerminal: Boolean) {
        SUCCESS(false),
        SUCCESS_GBA_FAILED(false),
        NDS_FAILED(true),
        BIOS_FAILED(true),
        // Set in Kotlin only: the GBA core's setup returns a Boolean, not a code
        GBA_FAILED(true),
    }

    enum class FirmwareLoadResult {
        SUCCESS,
        BIOS9_MISSING,
        BIOS9_BAD,
        BIOS7_MISSING,
        BIOS7_BAD,
        FIRMWARE_MISSING,
        FIRMWARE_BAD,
        FIRMWARE_NOT_BOOTABLE,
        DSI_BIOS9_MISSING,
        DSI_BIOS9_BAD,
        DSI_BIOS7_MISSING,
        DSI_BIOS7_BAD,
        DSI_NAND_MISSING,
        DSI_NAND_BAD
    }

    enum class GbaSlotType {
        NONE,
        GBA_ROM,
        RUMBLE_PAK,
        MEMORY_EXPANSION,
        MOTION_PAK_HOMEBREW,
        MOTION_PAK_RETAIL,
    }

	external fun setupEmulator(
        emulatorConfiguration: EmulatorConfiguration,
        dsiCameraSource: DSiCameraSource?,
        screenshotBuffer: ByteBuffer,
    )

    /** Sets up a GBA run in place of [setupEmulator] and [loadRom]; false if the ROM or the save fails to load. */
    fun setupGbaEmulator(emulatorConfiguration: EmulatorConfiguration, romUri: Uri, sramUri: Uri, screenshotBuffer: ByteBuffer): Boolean {
        return setupGbaEmulatorInternal(emulatorConfiguration, romUri.toString(), sramUri.toString(), screenshotBuffer)
    }

    private external fun setupGbaEmulatorInternal(emulatorConfiguration: EmulatorConfiguration, romPath: String, savePath: String, screenshotBuffer: ByteBuffer): Boolean

    external fun setupCheats(cheats: Array<Cheat>)

    /** The GBA core's cheats, one code each with its lines split by '\n', applied before its next frame; dropped when [romCrc32] is not the loaded game's. */
    external fun setupGbaCheats(codes: Array<String>, romCrc32: Int)

    /** The whole-ROM CRC32 of the loaded GBA game, or null when no GBA game is loaded. */
    fun getGbaRomCrc32(): UInt? {
        return getGbaRomCrc32Internal().takeIf { it >= 0 }?.toUInt()
    }

    private external fun getGbaRomCrc32Internal(): Long

    external fun setupAchievements(achievements: Array<RASimpleAchievement>, leaderboards: Array<RASimpleLeaderboard>, richPresenceScript: String?)

    external fun unloadRetroAchievementsData()

    external fun getRichPresenceStatus(): String?

    external fun getRuntimeAchievements(): Array<RASimpleRuntimeAchievement>

    /** Gives the emulator the game's Lua scripts with shared [modules] and [images]; call between setupEmulator and startEmulation. */
    external fun setupLuaScripts(scripts: Array<LuaScriptSetup>, modules: Array<LuaScriptModule>, images: Array<LuaScriptImage>, areStateLoadsAllowed: Boolean)

    /** Switches off the script at [scriptId] before the next frame runs. */
    external fun disableLuaScript(scriptId: Int)

    /** Switches a stopped script back on before the next frame, reloading it and calling on_load(). */
    external fun enableLuaScript(scriptId: Int)

    /** Restarts (or starts) the script at [scriptId] with new [options] before the next frame, keeping its storage. */
    external fun restartLuaScript(scriptId: Int, options: Array<LuaScriptOptionValue>)

    /** Takes the scripts' storage snapshots waiting to be saved, also after [stopEmulation]. */
    external fun drainLuaData(): Array<LuaScriptDataSnapshot>?

    /** Controller sticks for Lua scripts, from -1 to 1 (down and right are positive). */
    external fun updateLuaSticks(leftX: Float, leftY: Float, rightX: Float, rightY: Float)

    /** The WideMelon camera window for melon.wide.camera(): center offsets in DS pixels and zoom (1 = native). */
    external fun updateWideCamera(x: Float, zoom: Float, y: Float)

    /** What the Pokemon game is doing (GameScene), or UNKNOWN; asking keeps the field read running for a few seconds, any thread. */
    external fun getGameScene(): Int

	fun loadRom(romUri: Uri, sramUri: Uri, gbaSlotType: GbaSlotType, gbaRomUri: Uri?, gbaSramUri: Uri?): LoadResult {
        val loadResult = loadRomInternal(romUri.toString(), sramUri.toString(), gbaSlotType.ordinal, gbaRomUri?.toString(), gbaSramUri?.toString())
        return when (loadResult) {
            0 -> LoadResult.SUCCESS
            1 -> LoadResult.SUCCESS_GBA_FAILED
            2 -> LoadResult.NDS_FAILED
            3 -> LoadResult.BIOS_FAILED
            else -> throw RuntimeException("Unknown load result")
        }
    }

    fun bootFirmware(): FirmwareLoadResult {
        val loadResult = bootFirmwareInternal()
        return FirmwareLoadResult.entries[loadResult]
    }

    private external fun loadRomInternal(romPath: String, sramPath: String, gbaSlotType: Int, gbaRomPath: String?, gbaSramPath: String?): Int

    private external fun bootFirmwareInternal(): Int

	external fun startEmulation()

    /** Presents the frame for the vsync at [vsyncTimeNs], waiting until [deadlineNs] for a due frame; fills [depthCamera] first. */
    external fun presentFrame(deadlineNs: Long, vsyncTimeNs: Long, depthCamera: FloatArray, frameRenderCallback: FrameRenderCallback)

    /** Publishes a display vsync timestamp (CLOCK_MONOTONIC) for frame pacing; call it from the vsync thread. */
    external fun onDisplayVsync(vsyncTimeNs: Long)

    /** Whether the emulator thread is parked by a pause and [presentedFrameSequence] is the newest frame, so no new frame can come. */
    external fun isPresentIdle(presentedFrameSequence: Long): Boolean

	external fun getFPS(): Float

    /** The Compute shader batch that has run for 1 s or more as (programs done shl 16) or count, or 0 when none has. */
    external fun getShownShaderBuild(): Int

    /** Enables or disables per-frame performance capture; call it from the thread that drains samples. */
    external fun setPerformanceCaptureEnabled(enabled: Boolean)

    /** Turns the native debug log on or off: core messages, CPU heartbeat and exception checks. */
    external fun setDebugLogEnabled(enabled: Boolean)

    /** Debug builds only: the debug.melonade.* switches for the next game; call before [setupEmulator]. */
    external fun setDebugSwitches(switches: String)

    /** Debug builds only: the switches the running game read that had a value, and where each came from. */
    external fun getActiveDebugSwitches(): String

    // The frame sample field order is in docs/code-notes.md.
    external fun drainPerformanceFrameSamples(buffer: LongArray): Int

    /** Turns the overlay's frame intervals on for [owner], or off unless another owner turned them on since; call it from the draining thread. */
    external fun setOverlayFrameCaptureEnabled(enabled: Boolean, owner: Long)

    /** Takes the frame intervals (ns) since the last drain into [buffer], dropping any that don't fit; returns the count. */
    external fun drainOverlayFrameIntervals(buffer: LongArray): Int

    /** Bytes of the textures, buffers and renderbuffers the app has allocated on the GPU now; any thread. */
    external fun getGpuMemoryBytes(): Long

    /** Counts GPU memory the Kotlin side allocates (negative when freed), which getGpuMemoryBytes can't see on its own. */
    external fun addKotlinGpuMemoryBytes(deltaBytes: Long)

    /** Number of frame samples dropped because the capture buffer was full since capture was last enabled. */
    external fun getDroppedPerformanceFrameSampleCount(): Long

    private external fun getPerformanceFrameSampleFieldCount(): Int

    private external fun getAudioDiagnosticsTotalCount(): Int

    /** Fills [totals] ([AUDIO_TOTAL_COUNT] entries) with audio output counters, counted only while the debug log or capture is on. */
    external fun getAudioDiagnosticsTotals(totals: LongArray)

    /** The audio output stream's facts as space-separated key=value pairs, or null if no stream is open. */
    external fun getAudioStreamInfo(): String?

    /** Takes the audio stream events recorded since capture started into [timestamps], [names] and [details]; returns the count. */
    external fun drainAudioStreamEvents(timestamps: LongArray, names: Array<String?>, details: Array<String?>): Int

    /** Current emulation state as PERF_STATE_FLAG_* flags. */
    external fun getPerformanceEmulationStateFlags(): Int

	external fun pauseEmulation()

	external fun resumeEmulation()

    external fun resetEmulation()

    /** Ends multiplayer for the running game; before anything waits for the emulator thread, which can sit in a frame while the host is paused. */
    external fun closeMultiplayerSession()

    /** Whether a multiplayer session or online play is on or connecting; like all multiplayer calls it can wait, so not on the main thread. */
    external fun isPlayingWithOthers(): Boolean

    /** The session's status, a MultiplayerStatus ordinal; without a DS game the multiplayer calls do nothing. */
    external fun getMultiplayerStatus(): Int

    external fun getMultiplayerPlayers(): Array<MultiplayerPlayer>

    external fun getMultiplayerGames(): Array<MultiplayerGame>

    /** Starts a session with [playerName] in UTF-8; false if it failed or one is on already. */
    external fun hostMultiplayer(playerName: ByteArray, maxPlayers: Int): Boolean

    /** As [hostMultiplayer], but blocks for up to 5 s; [leaveMultiplayer] makes it fail. */
    external fun joinMultiplayer(playerName: ByteArray, address: ByteArray): Boolean

    external fun leaveMultiplayer()

    external fun startMultiplayerDiscovery(): Boolean

    external fun stopMultiplayerDiscovery()

	external fun stopEmulation()

    fun saveState(path: Uri): Boolean {
        return saveStateInternal(path.toString())
    }

    private external fun saveStateInternal(path: String): Boolean

    fun loadState(path: Uri): Boolean {
        return loadStateInternal(path.toString())
    }

    private external fun loadStateInternal(path: String): Boolean

    external fun loadRewindState(rewindSaveState: RewindSaveState): Boolean

    external fun getRewindWindow(): RewindWindow

	external fun onScreenTouch(x: Int, y: Int)

	external fun onScreenRelease()

	fun onInputDown(input: Input) {
        onKeyPress(input.keyCode)
    }

	fun onInputUp(input: Input) {
        onKeyRelease(input.keyCode)
    }

    private external fun onKeyPress(key: Int)

    private external fun onKeyRelease(key: Int)

    /** Waits for the next frame's screenshot in the screenshot buffer and writes its width and height into [size]. */
    external fun takeScreenshot(size: IntArray): Boolean

    external fun setFastForwardEnabled(enabled: Boolean)

    external fun setMicrophoneEnabled(enabled: Boolean)

    external fun updateEmulatorConfiguration(emulatorConfiguration: EmulatorConfiguration)

    external fun updateMotionData(ax: Float, ay: Float, az: Float, rx: Float, ry: Float, rz: Float)

    /** Sets the top screen's 3D view width and the WideMelon margin before the next frame (0 = normal width, no margin). */
    external fun setWideView(width: Int, margin: Int)

    /** More columns and rows of the DS top screen's 3D on each side of the wide view (negative for fewer) from the next frame, for a camera that looks around; any thread. */
    external fun setLookBand(left: Int, right: Int, top: Int, bottom: Int)

    /** How far the running game's frames follow [setLookBand], as LookLimits.unpack takes it, 0 for a renderer whose frames don't; any thread. */
    external fun getLookLimits(): Int

    /** EXPAND in the running GBA game from its next frame: [sideMargin] more columns at each side, [rowMargin] more rows above and below; plain frames for a game it doesn't know. */
    external fun setGbaWideView(enabled: Boolean, sideMargin: Int, rowMargin: Int, offsetX: Int, offsetY: Int)

    /** Whether EXPAND knows the GBA game whose whole ROM has [romCrc32]; needs no running game, any thread. */
    external fun isExpandKnown(romCrc32: Int): Boolean

    /** Whether the running GBA game has a companion screen; any thread. */
    external fun hasGbaCompanion(): Boolean

    /** Writes the newest [status] of the running game's companion, in GbaCompanionSource's order, and has the emulator read the next one; false without a companion. */
    external fun askGbaCompanion(status: IntArray): Boolean

    /** Draws the companion's map [mapId] into [pixels] as 0xAARRGGBB, for a background thread; false when the game is on another map by now. */
    external fun drawGbaCompanionMap(mapId: Int, pixels: IntArray): Boolean

    /** Draws the companion's chip [id] into [icon] (16x16) and [picture] (64x56) as 0xAARRGGBB and returns its name, description and damage (empty for none); null for no such chip. */
    external fun loadGbaCompanionChip(id: Int, icon: IntArray, picture: IntArray): Array<String>?

    /** Sets the largest on-screen scale over every surface (0 when unknown) for the output cap; call only on change. */
    external fun setOutputScaleNeed(need: Int)

    /** Sets whether any surface debands the frame, for the output cap; call only on change. */
    external fun setOutputDeband(deband: Boolean)

    /** Sets which DS screens active surfaces show (OVERLAY_SCREEN_* bits) so the compositor can skip hidden halves. */
    external fun setShownScreens(mask: Int)
}