package me.magnum.melonds.ui.common.rom

import android.app.Activity
import android.app.ActivityOptions
import android.content.Intent
import android.os.Bundle
import android.view.Display
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LaunchStepLog
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.EmulatorActivity
import javax.inject.Inject

/** Starts games and firmware from our UI; a GBA game goes to the built-in screen the player chose, or to display 0 beside an external monitor. */
class RomLauncher @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val builtInPanels: BuiltInPanels,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
    private val dualScreenLayoutController: DualScreenLayoutController,
) {

    private companion object {
        const val TAG = "RomLauncher"
    }

    /** Starts [rom] from the library [activity]; a GBA game goes to its screen, and the library opens again when it exits. */
    fun startRom(activity: Activity, rom: Rom) {
        val intent = EmulatorActivity.getRomEmulatorActivityIntent(activity, rom)
        val gbaDisplayId = if (rom.system == RomSystem.GBA) getGbaDisplayId(activity) else null
        if (gbaDisplayId != null) {
            intent.putExtra(EmulatorActivity.KEY_FROM_LIBRARY, true)
            // The library leaves first, so the game gets a task of its own: the app icon can then open a library beside it, and the library opens again at exit
            if (dualScreenLayoutController.getLiveEmulatorDisplayId() == null) {
                activity.finishAndRemoveTask()
            }
        }
        startEmulator(activity, intent, gbaDisplayId)
    }

    /** Starts the emulator, throwing what a start with no launch display throws; [isFromOurUi] is false for a frontend's start that the library passes on. */
    fun startEmulator(activity: Activity, intent: Intent, gbaDisplayId: Int?, isFromOurUi: Boolean = true) {
        // A start without it runs in a task of its own on a device with a second screen
        if (isFromOurUi) {
            intent.putExtra(EmulatorActivity.KEY_FROM_OUR_UI, true)
        }
        LaunchStepLog.mark("library starts activity")
        try {
            activity.startActivity(intent, getLaunchOptions(activity, gbaDisplayId))
        } catch (e: SecurityException) {
            // Android can refuse an app's activity on some displays; the game then starts as before step 5
            DebugLog.warn(TAG, "Could not start the emulator on its display", e)
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
        } catch (e: IllegalArgumentException) {
            // The display went away in the meantime
            DebugLog.warn(TAG, "Could not start the emulator on its display", e)
            activity.startActivity(intent, defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper))
        }
    }

    /** The display for a GBA game, or null on a device with one screen. */
    private fun getGbaDisplayId(activity: Activity): Int? {
        return GbaScreenPlacement.startDisplayId(settingsRepository.getGbaGameScreen(), builtInPanels.getBottomPanelId(), builtInPanels::isOn)
            ?: Display.DEFAULT_DISPLAY.takeIf { secondaryDisplaySelector.getSecondScreen(activity) != null }
    }

    private fun getLaunchOptions(activity: Activity, gbaDisplayId: Int?): Bundle? {
        // A live emulator gets the start through onNewIntent() and must stay where it is while it asks to stop
        val displayId = GbaScreenPlacement.launchDisplayId(gbaDisplayId, dualScreenLayoutController.getLiveEmulatorDisplayId())
            ?: return defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper)
        DebugLog.event { "Game starts on display $displayId" }
        return ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle()
    }
}
