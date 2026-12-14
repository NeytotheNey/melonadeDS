package me.magnum.melonds.ui.common.rom

import android.app.Activity
import android.app.ActivityOptions
import android.content.Context
import android.os.Bundle
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.impl.system.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.EmulatorActivity
import javax.inject.Inject

/** Starts games from the library screens and picks the display a GBA game runs on. */
class RomLauncher @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
    private val dualScreenLayoutController: DualScreenLayoutController,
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

    /** Starts [rom] from the library [activity]; a GBA game goes to the screen the player chose, and the library opens again when it exits. */
    fun startRom(activity: Activity, rom: Rom) {
        val intent = EmulatorActivity.getRomEmulatorActivityIntent(activity, rom)
        if (rom.system == RomSystem.GBA) {
            intent.putExtra(EmulatorActivity.KEY_FROM_LIBRARY, true)
        }
        val gbaDisplayId = getGbaGameDisplayId(activity, rom)
        // The library leaves first, so the game gets a task of its own: the app icon can then open a library beside it, and the library opens again at exit
        if (gbaDisplayId != null && dualScreenLayoutController.getLiveEmulatorDisplayId() == null) {
            activity.finishAndRemoveTask()
        }
        try {
            activity.startActivity(intent, getLaunchOptions(activity, gbaDisplayId))
        } catch (e: SecurityException) {
            // Android can refuse an app's activity on some displays; the game then starts as before step 5
            DebugLog.warn(TAG, "Could not start the game on its display", e)
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
        } catch (e: IllegalArgumentException) {
            // The display went away in the meantime
            DebugLog.warn(TAG, "Could not start the game on its display", e)
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
        }
    }

    /** Launch options for a game or firmware started from our UI; [gbaDisplayId] is a GBA game's chosen display, else null. */
    fun getLaunchOptions(activity: Activity, gbaDisplayId: Int?): Bundle? {
        // A live emulator gets the start through onNewIntent() and must stay where it is while it asks to stop
        val displayId = GbaScreenPlacement.launchDisplayId(gbaDisplayId, dualScreenLayoutController.getLiveEmulatorDisplayId())
            ?: return defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper)
        DebugLog.event { "Game starts on display $displayId" }
        return ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle()
    }
}
