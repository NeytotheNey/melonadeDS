package me.magnum.melonds.domain.services

import android.net.Uri
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.domain.model.Cheat
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.RomInfo
import me.magnum.melonds.domain.model.camera.GbaExpandMargins
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import me.magnum.melonds.domain.model.emulator.FirmwareLaunchResult
import me.magnum.melonds.domain.model.emulator.LuaScriptStatus
import me.magnum.melonds.domain.model.emulator.RomLaunchInfo
import me.magnum.melonds.domain.model.emulator.RomLaunchResult
import me.magnum.melonds.domain.model.retroachievements.GameAchievementData
import me.magnum.melonds.domain.model.retroachievements.RAEvent
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rewind.RewindSaveState
import me.magnum.melonds.domain.model.rewind.RewindWindow
import me.magnum.melonds.impl.lua.LuaScriptStorage

interface EmulatorManager {

    val emulatorEvents: Flow<EmulatorEvent>

    /** Launch parameters: the cheats and the enabled Lua scripts, which may still be read while the ROM loads, whether scripts may load states, wide width and margin; [gbaWideView] gives EXPAND's margins just before a GBA game starts. */
    suspend fun loadRom(
        rom: Rom,
        romLaunchInfo: Deferred<RomLaunchInfo>,
        luaScripts: Deferred<LuaScriptStorage.LaunchScripts>,
        areLuaStateLoadsAllowed: Boolean,
        wideViewWidth: Int,
        wideViewMargin: Int = 0,
        gbaWideView: () -> GbaExpandMargins? = { null },
    ): RomLaunchResult

    /** Whether any Lua script sent at launch is still running; safe to call from any thread. */
    fun areLuaScriptsRunning(): Boolean

    /** The session's Lua scripts by ID: the ones sent at launch, then the ones that couldn't be read. */
    fun getLuaScripts(): List<LuaScriptStatus>

    /** The Lua script with this ID, or null if the session has none. */
    fun getLuaScript(scriptId: Int): LuaScriptStatus?

    /** Switches a running Lua script off for this session without changing the ROM config. */
    fun disableLuaScript(scriptId: Int)

    /** Switches a stopped Lua script back on; false if it doesn't exist, can't be read or already runs. */
    fun enableLuaScript(scriptId: Int): Boolean

    /** Restarts or starts a script with new option values; false if it doesn't exist or can't be read. */
    fun restartLuaScript(scriptId: Int, optionValues: Map<String, String>): Boolean

    suspend fun loadFirmware(consoleType: ConsoleType): FirmwareLaunchResult

    suspend fun updateRomEmulatorConfiguration(rom: Rom)

    /** Changes the running game's widescreen width and the camera's margin (0 for none) when the layout asks. */
    fun setWideView(width: Int, margin: Int)

    /** Changes the running GBA game's EXPAND margins when the layout or the camera asks. */
    suspend fun setGbaWideView(margins: GbaExpandMargins)

    suspend fun updateFirmwareEmulatorConfiguration(consoleType: ConsoleType)

    suspend fun getRewindWindow(): RewindWindow

    fun getFps(): Float

    suspend fun pauseEmulator()

    suspend fun resumeEmulator()

    /** Adds the running game's play time so far to its library entry, as the stop does, and a pause with enough unsaved time. */
    suspend fun savePlayTime()

    suspend fun resetEmulator()

    /** [romInfo] is the game the cheats were read for; for a GBA game its key is the whole-ROM CRC32, so the core drops a list for another game. */
    suspend fun updateCheats(cheats: List<Cheat>, romInfo: RomInfo)

    /** The whole-ROM CRC32 of the running GBA game, which keys its cheats; null without one. */
    fun getGbaRomCrc32(): UInt?
    suspend fun setupRetroAchievements(achievementData: GameAchievementData)
    suspend fun unloadRetroAchievementsData()

    suspend fun loadRewindState(rewindSaveState: RewindSaveState): Boolean

    suspend fun saveState(saveStateFileUri: Uri): Boolean

    suspend fun loadState(saveStateFileUri: Uri): Boolean

    suspend fun takeScreenshot(): Boolean

    /** Stops the game and returns when the emulator thread has ended; pause, resume, reset, rewind load and stop run in call order. */
    suspend fun stopEmulator()

    fun cleanEmulator()

    fun observeRetroAchievementEvents(): Flow<RAEvent>
}