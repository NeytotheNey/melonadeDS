package me.magnum.melonds.impl.system

import android.app.Activity
import android.app.ActivityManager
import android.app.ActivityOptions
import android.app.Application
import android.content.ComponentName
import android.content.Intent
import android.hardware.display.DisplayManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.Display
import android.view.ViewTreeObserver
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import kotlinx.coroutines.DelicateCoroutinesApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.ui.common.DualScreenNameActivity
import me.magnum.melonds.ui.common.SecondScreenSplashPresentation
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity
import me.magnum.melonds.ui.romlist.RomListActivity
import javax.inject.Inject

/**
 * Applies the dual-screen layout setting on a device with two built-in panels: the upper panel (display 0) and the lower panel. The app
 * acts as one unit across both panels:
 *
 * - Launch: the menus go to the lower panel and [DualScreenNameActivity] shows the app name on the upper panel, from whichever panel the
 *   app was launched.
 * - Leaving: when the user leaves the app from one panel (Home, a gesture, the launcher), the app leaves the other panel too.
 * - Game: the game runs on the upper panel and its DS touch screen on the lower panel.
 * - Menus opened from the pause menu (settings, cheats) stay on the upper panel with the app name on the lower panel.
 *
 * Games keep their layout: the emulator and the layout editor run on display 0 and use the lower panel as their second display. A menu
 * activity is any app activity except the emulator, the layout editor and the name activity.
 *
 * - A menu activity that gains focus on display 0 moves its task to the lower panel, when no emulator or layout editor is alive and the
 *   task's root is the ROM list.
 * - A menu activity that gains focus on the lower panel starts the name activity on display 0. The name activity's window can't take the
 *   focus, so the focus goes back to the menu task when the name activity resumes.
 * - When the last emulator or layout editor finishes and the menus wait on the lower panel, the name activity comes back and the focus goes
 *   back to the menu task.
 * - A menu activity on display 0 that can't move (Settings or Cheats opened from a game) shows [SecondScreenSplashPresentation] on the lower
 *   panel.
 * - When an app activity stops without finishing, and after [LEAVE_CHECK_DELAY_MS] no app activity is started on its panel while one is
 *   started on the other panel, the user left the app from that panel. The name activity finishes and the other tasks move to the back.
 *
 * The positions are evaluated when an activity's window gains focus. When Android moves an existing task to another display, the activity
 * isn't recreated and it still reports the old display at its start; the move is applied before its window gains focus. The next activity
 * gains focus before the previous one stops, so the presentations overlap and the launcher doesn't show between activities.
 */
class DualScreenLayoutController @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) : Application.ActivityLifecycleCallbacks {

    private companion object {
        const val MOVE_REQUEST_INTERVAL_MS = 1000L

        /**
         * How long to wait after an activity stops before deciding that the user left the app from its panel. Our own transitions start the
         * next activity before the previous one stops, so they don't need the wait. Only a task move between the panels starts the same
         * activity again after its stop, within a few frames. 500 ms leaves room for a slow device, and the other panel only shows the
         * app for that time after the user left.
         */
        const val LEAVE_CHECK_DELAY_MS = 500L
    }

    private val handler = Handler(Looper.getMainLooper())

    /** Activities that are created and not destroyed yet. */
    private val createdActivities = mutableSetOf<Activity>()
    private val startedActivities = mutableSetOf<Activity>()
    private val presentations = mutableMapOf<Activity, SecondScreenSplashPresentation>()
    private val focusListeners = mutableMapOf<Activity, ViewTreeObserver.OnWindowFocusChangeListener>()
    private val lastMoveRequestTimes = mutableMapOf<Int, Long>()

    /** The task of the last menu activity that gained focus on the lower panel. The focus goes back to it from the upper panel. */
    private var menuTaskId = -1

    @OptIn(DelicateCoroutinesApi::class)
    fun register(application: Application) {
        application.registerActivityLifecycleCallbacks(this)

        // The setting is changed from the settings screen, which is visible, so apply it to the started activities at once. Tasks on the
        // lower panel stay there when it's turned off
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeDualScreenLayoutEnabled().distinctUntilChanged().collect { enabled ->
                if (!enabled) {
                    finishNameActivity()
                }
                startedActivities.filter { it.isMenu() }.forEach(::onFocusGained)
            }
        }
    }

    override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) {
        createdActivities.add(activity)
        if (activity.ownsSecondDisplay()) {
            finishNameActivity()
        }
    }

    override fun onActivityStarted(activity: Activity) {
        startedActivities.add(activity)
        if (activity.ownsSecondDisplay()) {
            // The emulator adds its presentation only once, so a splash shown by an activity it opened (cheats, settings) would stay above it
            presentations.keys.toList().forEach(::dismiss)
            finishNameActivity()
            return
        }
        if (!activity.isMenu()) {
            return
        }
        // Focus loss is ignored: dialogs, menus and the notification shade take the focus while the activity stays visible
        val listener = ViewTreeObserver.OnWindowFocusChangeListener { hasFocus -> if (hasFocus) onFocusGained(activity) }
        focusListeners[activity] = listener
        activity.window.decorView.viewTreeObserver.addOnWindowFocusChangeListener(listener)
    }

    override fun onActivityResumed(activity: Activity) {
        if (activity !is DualScreenNameActivity) {
            return
        }
        // Android restored the name activity without the menus, for example in a new process after the old one died. Its window can't
        // take the focus, so it would hold display 0 without a menu task to give the focus to, and the keys would get no answer
        if (createdActivities.none { it.isMenu() && it.taskId == menuTaskId && !it.isFinishing }) {
            activity.finishAndRemoveTask()
            return
        }
        // The name activity's window can't take the focus, so the focus goes back to the menus now. The name task is already placed on
        // display 0 at this point, so this can't undo its start
        moveMenuTaskToFront(activity)
    }

    override fun onActivityPaused(activity: Activity) {
        // The earliest step of a game exit: the name activity covers display 0 before the launcher shows there
        if (activity.ownsSecondDisplay() && activity.isFinishing) {
            onOwnerFinishing()
        }
    }

    override fun onActivityStopped(activity: Activity) {
        startedActivities.remove(activity)
        focusListeners.remove(activity)?.let { activity.window.decorView.viewTreeObserver.removeOnWindowFocusChangeListener(it) }
        dismiss(activity)
        // The user left the app. A relaunch after a move to another display stops the activity too, which is not the user leaving
        if (activity.isMenu() && !activity.isChangingConfigurations && startedActivities.none { it.isMenu() }) {
            finishNameActivity()
        }
        // A finishing activity (Back, a game exit, the name activity) and a recreated activity are not the user leaving the app
        if (!activity.isFinishing && !activity.isChangingConfigurations) {
            scheduleLeaveCheck(activity)
        }
    }

    override fun onActivityDestroyed(activity: Activity) {
        createdActivities.remove(activity)
    }

    /**
     * Places [activity], a menu activity whose window gained focus, and its splash.
     */
    private fun onFocusGained(activity: Activity) {
        val lowerPanel = getLowerPanel(activity)
        val splashDisplay = when {
            lowerPanel == null -> null
            // A menu opened from the emulator or the layout editor (settings, cheats) shares its task, so moving the task would move the game too
            ownerAliveInTask(activity.taskId) -> lowerPanel.takeIf { activity.currentDisplayId == Display.DEFAULT_DISPLAY }
            activity.currentDisplayId != Display.DEFAULT_DISPLAY -> {
                // A game in the background (Home during a game) doesn't own display 0, so only a visible one keeps the name activity away
                if (!ownerStarted()) {
                    showNameActivity(activity)
                }
                null
            }
            ownerStarted() -> lowerPanel.takeIf { activity.currentDisplayId == Display.DEFAULT_DISPLAY }
            requestMoveToLowerPanel(activity, lowerPanel) -> null
            else -> lowerPanel
        }
        showSplash(activity, splashDisplay)
    }

    /**
     * Returns the lower panel for [activity] when the dual-screen layout applies to it, or null. The setting must be on and the device's
     * display mapper must see display 0 and the other panel as built-in panels. From display 0, the lower panel is the second display that
     * the emulator would use. On another display, it's the activity's own display.
     */
    private fun getLowerPanel(activity: Activity): Display? {
        if (!settingsRepository.isDualScreenLayoutEnabled()) {
            return null
        }

        // The activity's display is updated in the same step as its decor view's display when Android moves it to another display
        val currentDisplay = ContextCompat.getDisplayOrDefault(activity)
        val upperPanel: Display
        val lowerPanel: Display
        if (currentDisplay.displayId == Display.DEFAULT_DISPLAY) {
            upperPanel = currentDisplay
            lowerPanel = secondaryDisplaySelector.getSecondaryDisplay(activity) ?: return null
        } else {
            upperPanel = activity.getSystemService<DisplayManager>()?.getDisplay(Display.DEFAULT_DISPLAY) ?: return null
            lowerPanel = currentDisplay
        }

        return lowerPanel.takeIf { deviceLayoutDisplayMapper.areBuiltInPanels(upperPanel, lowerPanel) }
    }

    /**
     * Starts the name activity on display 0 for [menu], a menu activity on the lower panel, unless it's already there.
     */
    private fun showNameActivity(menu: Activity) {
        menuTaskId = menu.taskId
        if (startedActivities.none { it is DualScreenNameActivity && it.currentDisplayId == Display.DEFAULT_DISPLAY }) {
            startNameActivity(menu)
        }
    }

    private fun startNameActivity(menu: Activity) {
        val intent = Intent(menu, DualScreenNameActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        menu.startActivity(intent, ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle())
    }

    private fun finishNameActivity() {
        createdActivities.filter { it is DualScreenNameActivity && !it.isFinishing }.forEach { it.finishAndRemoveTask() }
    }

    /**
     * Moves the task of [activity] to [lowerPanel]. Returns false when the task can't be moved, because its root is not the ROM list.
     */
    private fun requestMoveToLowerPanel(activity: Activity, lowerPanel: Display): Boolean {
        val intent = getMoveIntent(activity) ?: return false

        // The activity can gain focus again before the move is applied
        val taskId = activity.taskId
        val now = SystemClock.elapsedRealtime()
        val lastRequestTime = lastMoveRequestTimes[taskId]
        if (lastRequestTime != null && now - lastRequestTime < MOVE_REQUEST_INTERVAL_MS) {
            return true
        }
        lastMoveRequestTimes[taskId] = now

        // The start throws if the display went away in the meantime
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(lowerPanel.displayId).toBundle()
        return runCatching { activity.startActivity(intent, options) }.isSuccess
    }

    /**
     * Returns an intent that moves the task of [activity] without changing its activities, or null when the task's root is not the ROM list.
     * Android finds the existing task from the intent, and moves it to the launch display.
     */
    private fun getMoveIntent(activity: Activity): Intent? {
        val taskId = activity.taskId
        val taskInfo = activity.getSystemService<ActivityManager>()?.appTasks.orEmpty().firstNotNullOfOrNull { appTask ->
            runCatching { appTask.taskInfo }.getOrNull()?.takeIf { it.taskId == taskId }
        }

        if (taskInfo == null) {
            // The emulator's task has the same affinity, so it replaces this task in the recents, and then in getAppTasks(). The launcher's
            // intent for the ROM list equals the base intent of a task that the launcher started, so Android moves that task unchanged
            if (createdActivities.none { it is RomListActivity && it.taskId == taskId }) {
                return null
            }
            return Intent.makeMainActivity(ComponentName(activity, RomListActivity::class.java))
                .addCategory(Intent.CATEGORY_LAUNCHER)
                .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }

        if (taskInfo.baseIntent.component?.className != RomListActivity::class.java.name) {
            return null
        }
        // The flags of the base intent (such as CLEAR_TASK) could clear the task, and a frontend's VIEW intent would start the ROM again
        return Intent(taskInfo.baseIntent).setFlags(Intent.FLAG_ACTIVITY_NEW_TASK).apply {
            if (action == Intent.ACTION_VIEW) {
                data = null
            }
        }
    }

    /**
     * Checks after [LEAVE_CHECK_DELAY_MS] whether the user left the app from the panel of [activity], which just stopped.
     */
    private fun scheduleLeaveCheck(activity: Activity) {
        val lowerPanel = getLowerPanel(activity) ?: return
        val panelId = activity.currentDisplayId
        val otherPanelId = if (panelId == Display.DEFAULT_DISPLAY) lowerPanel.displayId else Display.DEFAULT_DISPLAY
        handler.postDelayed({ leaveIfUserLeftFromPanel(activity, panelId, otherPanelId) }, LEAVE_CHECK_DELAY_MS)
    }

    /**
     * Moves the app away from [otherPanelId] when no app activity is started on [panelId], where [stopped] stopped, while one is still
     * started on [otherPanelId]. The user left the app from [panelId], so the app leaves both panels.
     */
    private fun leaveIfUserLeftFromPanel(stopped: Activity, panelId: Int, otherPanelId: Int) {
        // Our task move between the panels starts the same activity again
        if (stopped in startedActivities) {
            return
        }
        val visible = startedActivities.filter { !it.isFinishing }
        // A screen-off stops the activities on both panels, so nothing is left on the other panel
        if (visible.any { it.currentDisplayId == panelId } || visible.none { it.currentDisplayId == otherPanelId }) {
            return
        }
        finishNameActivity()
        startedActivities.filter { !it.isFinishing }.distinctBy { it.taskId }.forEach { it.moveTaskToBack(true) }
    }

    /**
     * Brings the name activity back and gives the focus back to the menus when the last emulator or layout editor finishes while the menus
     * wait on the lower panel.
     */
    private fun onOwnerFinishing() {
        if (ownerAlive()) {
            return
        }
        val menu = createdActivities.lastOrNull { it.isMenu() && it.taskId == menuTaskId && !it.isFinishing } ?: return
        if (menu.currentDisplayId == Display.DEFAULT_DISPLAY || getLowerPanel(menu) == null) {
            return
        }
        startNameActivity(menu)
        moveMenuTaskToFront(menu)
    }

    /**
     * Moves the menu task to the front, so the lower panel becomes the focused display again.
     */
    private fun moveMenuTaskToFront(activity: Activity) {
        // By task id: getAppTasks() misses the menu task once the emulator's task has replaced it in the recents. Needs REORDER_TASKS
        runCatching { activity.getSystemService<ActivityManager>()?.moveTaskToFront(menuTaskId, 0) }
    }

    /**
     * Moves the splash of [activity] to [display], or removes it when [display] is null.
     */
    private fun showSplash(activity: Activity, display: Display?) {
        val presentation = presentations[activity]
        if (presentation != null && presentation.display.displayId == display?.displayId) {
            return
        }

        dismiss(activity)
        if (display == null) {
            return
        }

        val newPresentation = SecondScreenSplashPresentation(activity, display)
        // show() throws if the display went away in the meantime
        if (runCatching { newPresentation.show() }.isSuccess) {
            presentations[activity] = newPresentation
            // A presentation cancels itself when its display goes away; forget it so a later focus can show it again
            newPresentation.setOnDismissListener { presentations.remove(activity, newPresentation) }
        }
    }

    private fun dismiss(activity: Activity) {
        presentations.remove(activity)?.dismiss()
    }

    /** Whether an emulator or a layout editor is created and not finishing. */
    private fun ownerAlive() = createdActivities.any { it.ownsSecondDisplay() && !it.isFinishing }

    /** Whether an emulator or a layout editor is created, not finishing, and in the task [taskId]. */
    private fun ownerAliveInTask(taskId: Int) = createdActivities.any { it.ownsSecondDisplay() && !it.isFinishing && it.taskId == taskId }

    /** Whether an emulator or a layout editor is started, so it's visible on display 0. */
    private fun ownerStarted() = startedActivities.any { it.ownsSecondDisplay() && !it.isFinishing }

    private fun Activity.ownsSecondDisplay() = this is EmulatorActivity || this is LayoutEditorActivity

    private fun Activity.isMenu() = !ownsSecondDisplay() && this !is DualScreenNameActivity

    private val Activity.currentDisplayId get() = ContextCompat.getDisplayOrDefault(this).displayId

    override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
}
