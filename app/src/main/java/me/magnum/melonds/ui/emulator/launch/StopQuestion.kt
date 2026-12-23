package me.magnum.melonds.ui.emulator.launch

import android.content.Context
import android.content.DialogInterface
import android.content.Intent
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import me.magnum.melonds.R
import me.magnum.melonds.ui.emulator.EmulatorViewModel
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.LaunchArgs

/** The "Stop emulation?" question a new start asks while a game runs; [onStopConfirmed] gets the start the player said OK to. */
class StopQuestion(
    private val context: Context,
    private val viewModel: EmulatorViewModel,
    private val activeOverlays: EmulatorOverlayTracker,
    private val coverSession: () -> Unit,
    private val returnToSession: () -> Unit,
    private val scheduleFreeScreenReport: () -> Unit,
    private val onStopConfirmed: (launchIntent: Intent, launchArgs: LaunchArgs) -> Unit,
) {
    // The start "Stop emulation?" waits to answer, null when it is not open; the answer may end the session, so nothing is closed until then
    var pendingLaunchIntent: Intent? = null
        private set
    private var stopQuestion: DialogInterface? = null

    fun handleLaunchRequest(intent: Intent) {
        val launchArgs = LaunchArgs.fromIntent(intent)
        if (launchArgs == null)
            return

        val currentState = viewModel.emulatorState.value
        if (currentState.isRunning()) {
            // If the same ROM/firmware is already running, ignore the intent; an open question is the player's older wish, so it closes as with No
            if (viewModel.isRunning(launchArgs)) {
                cancelStopQuestion()
                return
            }
            // One question at a time: a start while it is open replaces the start it answers
            if (pendingLaunchIntent != null) {
                pendingLaunchIntent = intent
                return
            }

            viewModel.pauseEmulator(false)
            // The pause menu can be on the other display, where the question doesn't cover it
            coverSession()

            activeOverlays.addActiveOverlay(EmulatorOverlay.SWITCH_NEW_ROM_DIALOG)
            pendingLaunchIntent = intent
            val dialog = MaterialAlertDialogBuilder(context)
                    .setTitle(context.getString(R.string.title_emulator_running))
                    .setMessage(context.getString(R.string.message_stop_emulation))
                    .setPositiveButton(R.string.ok) { _, _ ->
                        val launchIntent = pendingLaunchIntent ?: return@setPositiveButton
                        val launchIntentArgs = LaunchArgs.fromIntent(launchIntent) ?: return@setPositiveButton
                        endStopQuestion()
                        onStopConfirmed(launchIntent, launchIntentArgs)
                    }
                    .setNegativeButton(R.string.no) { _, _ ->
                        cancelStopQuestion()
                    }
                    .setOnDismissListener { closed ->
                        // Only Back or a touch outside gets here; a question ended already (OK, No, onDestroy) must not clear a newer one
                        if (closed !== stopQuestion) {
                            return@setOnDismissListener
                        }
                        endStopQuestion()
                        // The old session goes on; a library the player opened meanwhile stays
                        scheduleFreeScreenReport()
                    }
                    .setOnCancelListener { cancelled ->
                        if (cancelled === stopQuestion) {
                            cancelStopQuestion()
                        }
                    }
                    .show()
            stopQuestion = dialog
        }
    }

    // Now, not in the dialog's posted listeners, so a start handled before them opens its own question
    private fun cancelStopQuestion() {
        val question = stopQuestion ?: return
        endStopQuestion()
        question.dismiss()
        returnToSession()
        scheduleFreeScreenReport()
    }

    private fun endStopQuestion() {
        activeOverlays.removeActiveOverlay(EmulatorOverlay.SWITCH_NEW_ROM_DIALOG)
        pendingLaunchIntent = null
        stopQuestion = null
    }

    /** Clears the state, then dismisses an open question, for the activity's onDestroy(). */
    fun release() {
        val question = stopQuestion
        stopQuestion = null
        pendingLaunchIntent = null
        question?.dismiss()
    }
}
