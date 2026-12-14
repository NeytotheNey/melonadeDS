package me.magnum.melonds.ui.common.rom

import android.app.Activity
import android.app.ActivityOptions
import android.content.Context
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.ui.emulator.EmulatorActivity
import javax.inject.Inject

/** Starts games from the library screens and picks the display a GBA game runs on. */
class RomLauncher @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) {

    private companion object {
        const val TAG = "RomLauncher"
    }

    /** The display the GBA game [rom] runs on, or null for a DS game or on a device with one screen. */
    fun getGbaGameDisplayId(context: Context, rom: Rom): Int? {
        if (rom.system != RomSystem.GBA) {
            return null
        }
        return GbaScreenPlacement.gameDisplayId(settingsRepository.getGbaGameScreen(), secondaryDisplaySelector.getSecondScreen(context)?.displayId)
    }

    /** Starts [rom] from the library [activity]; a GBA game names the library's task, which DualScreenLayoutController moves away while the game runs. */
    fun startRom(activity: Activity, rom: Rom) {
        val intent = EmulatorActivity.getRomEmulatorActivityIntent(activity, rom)
        val gbaDisplayId = getGbaGameDisplayId(activity, rom)
        if (gbaDisplayId == null) {
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
            return
        }

        DebugLog.event { "GBA game starts on display $gbaDisplayId, library task ${activity.taskId}" }
        intent.putExtra(EmulatorActivity.KEY_LIBRARY_TASK_ID, activity.taskId)
        try {
            activity.startActivity(intent, ActivityOptions.makeBasic().setLaunchDisplayId(gbaDisplayId).toBundle())
        } catch (e: SecurityException) {
            // Android can refuse an app's activity on some displays; the game then starts where a DS game would
            DebugLog.warn(TAG, "Could not start the GBA game on display $gbaDisplayId", e)
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
        }
    }
}
