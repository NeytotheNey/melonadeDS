package me.magnum.melonds.ui.emulator.launch

import android.app.ActivityManager
import android.app.ActivityOptions
import android.content.Intent
import android.content.pm.PackageManager
import android.util.Log
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GameTaskPlacement
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.layout.devicemapper.defaultDisplayLaunchOptions
import me.magnum.melonds.impl.system.DualScreenLayoutController
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.emulator.model.LaunchArgs

/** Passes a start on to the emulator that is already alive or to a task of its own, for [activity]. */
class GameTaskStarter(
    private val activity: EmulatorActivity,
    private val dualScreenLayoutController: DualScreenLayoutController,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
    private val builtInPanels: BuiltInPanels,
) {
    private companion object {
        const val KEY_HANDED_OVER = "handed_over"
        // On the start that gave a game a task of its own, so it never moves again
        const val KEY_OWN_TASK_RESTART = "own_task_restart"
    }

    /** Hands this start to the emulator that is already alive and returns true, since singleTask reuses a task only on the start's display. */
    fun handOverToLiveEmulator(): Boolean {
        val liveEmulator = dualScreenLayoutController.getLiveEmulator(except = activity) ?: return false
        DebugLog.event { "Start handed to the emulator in task ${liveEmulator.taskId}" }
        // Not on our own display, where the start could reach this instance; not twice, so this can't loop
        val isOtherDisplay = ContextCompat.getDisplayOrDefault(liveEmulator).displayId != ContextCompat.getDisplayOrDefault(activity).displayId
        if (isOtherDisplay && !activity.intent.getBooleanExtra(KEY_HANDED_OVER, false) && startOnLiveEmulatorDisplay(liveEmulator)) {
            return true
        }
        liveEmulator.handleLaunchRequest(activity.intent)
        runCatching { activity.getSystemService<ActivityManager>()?.moveTaskToFront(liveEmulator.taskId, 0) }
        return true
    }

    /** Starts this activity's intent again on [liveEmulator]'s display, which reaches its onNewIntent() and passes on the sender's read grant. */
    private fun startOnLiveEmulatorDisplay(liveEmulator: EmulatorActivity): Boolean {
        // Only the grant flag: a sender's CLEAR_TASK would clear the live game's task
        val handOverIntent = Intent(activity.intent).setFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION).putExtra(KEY_HANDED_OVER, true)
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(ContextCompat.getDisplayOrDefault(liveEmulator).displayId).toBundle()
        return try {
            activity.startActivity(handOverIntent, options)
            true
        } catch (e: SecurityException) {
            // No read grant to pass on, or the display refuses us; the live emulator then gets the start directly
            DebugLog.warn("EmulatorActivity", "Could not hand the start over by a start", e)
            false
        } catch (e: IllegalArgumentException) {
            DebugLog.warn("EmulatorActivity", "Could not hand the start over by a start", e)
            false
        }
    }

    /** This activity's task when [launchIntent] must run in a task of its own instead, else null; also null when Android does not list it. */
    fun findTaskToLeave(launchIntent: Intent): ActivityManager.AppTask? {
        val ownTask = findOwnTask() ?: return null
        // The base intent, not the root activity: the launcher icon matches a task by it, and it stays the library's after the library is gone
        val baseComponent = runCatching { ownTask.taskInfo?.baseIntent?.component }.getOrNull() ?: return null
        val leaves = GameTaskPlacement.startsInOwnTask(
            hasSecondScreen = secondaryDisplaySelector.getSecondScreen(activity) != null,
            isEmulatorTaskBase = baseComponent.className == EmulatorActivity::class.java.name,
            isFromOurUi = launchIntent.getBooleanExtra(EmulatorActivity.KEY_FROM_OUR_UI, false),
            isRestartInOwnTask = launchIntent.getBooleanExtra(KEY_OWN_TASK_RESTART, false),
            canPassOnRead = canPassOnRead(launchIntent),
        )
        return ownTask.takeIf { leaves }
    }

    /** Whether [launchIntent] replaces a GBA game on the bottom screen with a game that needs both; a ROM of unknown system counts as one. */
    fun leavesBottomPanel(launchIntent: Intent, launchArgs: LaunchArgs): Boolean {
        return GbaScreenPlacement.replacementLeavesBottomPanel(
            replacesGbaGame = activity.keepsOtherScreenFree,
            isGbaStart = (launchArgs as? LaunchArgs.RomObject)?.rom?.system == RomSystem.GBA,
            gameDisplayId = ContextCompat.getDisplayOrDefault(activity).displayId,
            bottomPanelId = builtInPanels.getBottomPanelId(),
        ) && canPassOnRead(launchIntent)
    }

    fun findOwnTask(): ActivityManager.AppTask? {
        val ownTaskId = activity.taskId
        return activity.getSystemService<ActivityManager>()?.appTasks?.firstOrNull { runCatching { it.taskInfo?.taskId }.getOrNull() == ownTaskId }
    }

    /** Whether this app can grant read access to [launchIntent]'s URI, as the start in a task of its own must; a URI in an extra needs no grant. */
    private fun canPassOnRead(launchIntent: Intent): Boolean {
        val uri = launchIntent.data ?: return true
        return activity.checkCallingOrSelfUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) == PackageManager.PERMISSION_GRANTED
    }

    /** Starts [launchIntent] in a new task, right after this activity's task was removed. */
    fun startInOwnTask(launchIntent: Intent) {
        // Only these flags: the sender's flags are not ours to repeat, and the grant passes on the read access this activity got
        val ownTaskIntent = Intent(launchIntent)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
            .putExtra(KEY_OWN_TASK_RESTART, true)
        // Display 0 on built-in panels, as from our UI, since right after a task move this activity can still report the display the task left
        val options = defaultDisplayLaunchOptions(activity, deviceLayoutDisplayMapper)
            ?: ActivityOptions.makeBasic().setLaunchDisplayId(ContextCompat.getDisplayOrDefault(activity).displayId).toBundle()
        try {
            activity.startActivity(ownTaskIntent, options)
        } catch (e: SecurityException) {
            // The read grant was checked before, so the display refused us; Android then picks the display
            DebugLog.warn("EmulatorActivity", "Could not start the game on its display", e)
            startInOwnTaskOnAnyDisplay(ownTaskIntent)
        } catch (e: IllegalArgumentException) {
            // The display went away in the meantime
            DebugLog.warn("EmulatorActivity", "Could not start the game on its display", e)
            startInOwnTaskOnAnyDisplay(ownTaskIntent)
        }
    }

    private fun startInOwnTaskOnAnyDisplay(ownTaskIntent: Intent) {
        // The old task and game are gone already, so a failure here can only be logged
        runCatching { activity.startActivity(ownTaskIntent) }.onFailure { Log.e("EmulatorActivity", "Could not start the game in a task of its own", it) }
    }
}
