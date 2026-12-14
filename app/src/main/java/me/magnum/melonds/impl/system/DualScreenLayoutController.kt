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
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.ui.common.DualScreenNameActivity
import me.magnum.melonds.ui.common.SecondScreenSplashPresentation
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity
import me.magnum.melonds.ui.romlist.RomListActivity
import javax.inject.Inject
import javax.inject.Singleton

/** Applies the dual-screen layout setting on a device with two built-in panels, and keeps the other screen free of our tasks during a GBA game. */
@Singleton
class DualScreenLayoutController @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) : Application.ActivityLifecycleCallbacks {

    companion object {
        private const val MOVE_REQUEST_INTERVAL_MS = 1000L

        /** // Set while another app's activity (such as the file picker) is open, since it looks like the user left */
        @Volatile
        private var otherAppOpened = false

        /** Call right before the app opens another app's activity (a file picker), so that it doesn't count as leaving the app. */
        fun onOpeningOtherApp() {
            otherAppOpened = true
        }

        /** // Wait before deciding the user left: our own transitions resume an activity within a few frames, 500 ms covers slow devices */
        private const val LEAVE_CHECK_DELAY_MS = 500L

        /** // A pause or stop right after a menu move is not a leave: Android can bring the menu task over the name activity */
        private const val NO_LEAVE_AFTER_MOVE_MS = 1500L

        private const val KEY_PARKED_TASK_IDS = "dual_screen_parked_task_ids"
    }

    private val handler = Handler(Looper.getMainLooper())

    /** Activities that are created and not destroyed yet. */
    private val createdActivities = mutableSetOf<Activity>()
    private val startedActivities = mutableSetOf<Activity>()
    private val resumedActivities = mutableSetOf<Activity>()
    private val presentations = mutableMapOf<Activity, SecondScreenSplashPresentation>()
    private val focusListeners = mutableMapOf<Activity, ViewTreeObserver.OnWindowFocusChangeListener>()
    private val lastMoveRequestTimes = mutableMapOf<Int, Long>()

    /** The task of the last menu activity that gained focus on the lower panel, which the upper panel hands the focus back to. */
    private var menuTaskId = -1

    /** Our tasks moved to the back while a GBA game keeps the other screen free; saved with the emulator's state for a process death. */
    private val parkedTaskIds = mutableSetOf<Int>()

    @OptIn(DelicateCoroutinesApi::class)
    fun register(application: Application) {
        application.registerActivityLifecycleCallbacks(this)

        // Apply to started activities at once; lower-panel tasks stay there when turned off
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
        if (activity is EmulatorActivity) {
            savedInstanceState?.getIntArray(KEY_PARKED_TASK_IDS)?.let { parkedTaskIds.addAll(it.toList()) }
        }
        if (activity.ownsSecondDisplay()) {
            finishNameActivity()
        }
    }

    override fun onActivityStarted(activity: Activity) {
        startedActivities.add(activity)
        if (activity.ownsSecondDisplay()) {
            // The emulator adds its presentation once, so a splash shown by an activity it opened (cheats, settings) would stay above it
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
        resumedActivities.add(activity)
        otherAppOpened = false
        // Also after the player brought the library back with the app icon and then returned to the game
        if (activity is EmulatorActivity && activity.keepsOtherScreenFree) {
            parkOtherTasks(activity)
        }
        if (activity !is DualScreenNameActivity) {
            return
        }
        // A restored name activity without menus can't take focus and would hold display 0 with dead keys
        if (createdActivities.none { it.isMenu() && it.taskId == menuTaskId && !it.isFinishing }) {
            activity.finishAndRemoveTask()
            return
        }
        // The name window can't take focus, so give it back to the menus now
        moveMenuTaskToFront(activity)
    }

    override fun onActivityPaused(activity: Activity) {
        resumedActivities.remove(activity)
        // The earliest step of a game exit: the name activity covers display 0 before the launcher shows there
        if (activity.ownsSecondDisplay() && activity.isFinishing) {
            returnParkedTasks(activity)
            onOwnerFinishing()
        }
        // Pause comes ~1 s before stop after Home, so the other panel follows sooner
        if (!activity.isFinishing && !activity.isChangingConfigurations) {
            scheduleLeaveCheck(activity)
        }
    }

    override fun onActivityStopped(activity: Activity) {
        startedActivities.remove(activity)
        focusListeners.remove(activity)?.let { activity.window.decorView.viewTreeObserver.removeOnWindowFocusChangeListener(it) }
        dismiss(activity)
        // A relaunch after a display move or a file picker stops the activity without the user leaving
        if (activity.isMenu() && !activity.isChangingConfigurations && !otherAppOpened && startedActivities.none { it.isMenu() }) {
            finishNameActivity()
        }
        // A finishing activity (Back, a game exit, the name activity) and a recreated activity are not the user leaving the app
        if (!activity.isFinishing && !activity.isChangingConfigurations) {
            scheduleLeaveCheck(activity)
        }
    }

    override fun onActivityDestroyed(activity: Activity) {
        createdActivities.remove(activity)
        // A game removed from the recents finishes without the pause step; its parked tasks stay in the recents
        if (activity is EmulatorActivity && activity.isFinishing) {
            parkedTaskIds.clear()
        }
    }

    /** Places the menu [activity] whose window gained focus, and its splash. */
    private fun onFocusGained(activity: Activity) {
        val lowerPanel = getLowerPanel(activity)
        val splashDisplay = when {
            lowerPanel == null -> null
            // A menu opened from the emulator or layout editor (settings, cheats) shares its task, so moving the task would move the game
            ownerAliveInTask(activity.taskId) -> lowerPanel.takeIf { activity.currentDisplayId == Display.DEFAULT_DISPLAY && !gbaGameKeepsScreenFree() }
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

    /** Returns the lower panel for [activity] when the dual-screen layout applies, else null. */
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

    /** Starts the name activity on display 0 for the lower-panel [menu], unless it is already there. */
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

    /** Moves the task of [activity] to [lowerPanel]; false when its root is not the ROM list. */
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

    /** Returns an intent that moves the task of [activity] unchanged, or null when its root is not the ROM list. */
    private fun getMoveIntent(activity: Activity): Intent? {
        val taskId = activity.taskId
        val taskInfo = findAppTaskInfo(activity, taskId)

        if (taskInfo == null) {
            // The launcher's ROM list intent equals the task's base intent, so Android moves that task unchanged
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

    private fun findAppTaskInfo(activity: Activity, taskId: Int): ActivityManager.RecentTaskInfo? {
        return activity.getSystemService<ActivityManager>()?.appTasks.orEmpty().firstNotNullOfOrNull { appTask ->
            runCatching { appTask.taskInfo }.getOrNull()?.takeIf { it.taskId == taskId }
        }
    }

    /** Whether another app's activity is on top of task [taskId]; getRunningTasks() sees tasks getAppTasks() misses. */
    @Suppress("DEPRECATION")
    private fun hasOtherAppOnTop(activity: Activity, taskId: Int): Boolean {
        val task = activity.getSystemService<ActivityManager>()?.getRunningTasks(Int.MAX_VALUE)?.firstOrNull { it.taskId == taskId } ?: return false
        val topPackage = task.topActivity?.packageName ?: return false
        return topPackage != activity.packageName
    }

    /** Checks after [LEAVE_CHECK_DELAY_MS] whether the user left the app from the panel of [activity]. */
    private fun scheduleLeaveCheck(activity: Activity) {
        val lowerPanel = getLowerPanel(activity) ?: return
        val panelId = activity.currentDisplayId
        val otherPanelId = if (panelId == Display.DEFAULT_DISPLAY) lowerPanel.displayId else Display.DEFAULT_DISPLAY
        val taskId = activity.taskId
        handler.postDelayed({ leaveIfUserLeftFromPanel(activity, taskId, panelId, otherPanelId) }, LEAVE_CHECK_DELAY_MS)
    }

    /** Moves the app away from [otherPanelId] when none is resumed on [panelId] but one is started there. */
    private fun leaveIfUserLeftFromPanel(paused: Activity, taskId: Int, panelId: Int, otherPanelId: Int) {
        // A GBA game leaves the other screen to other apps, so leaving that screen is not leaving the game
        if (gbaGameKeepsScreenFree()) {
            return
        }
        // Our own transitions resume the same activity again (a task move between the panels) or the next one on the panel
        if (paused in resumedActivities || resumedActivities.any { !it.isFinishing && it.currentDisplayId == panelId }) {
            return
        }
        // A paused activity on the other panel is still visible there, so it counts
        if (startedActivities.none { !it.isFinishing && it.currentDisplayId == otherPanelId }) {
            return
        }
        // The menu task can come to display 0 over the name activity, and the name activity starts again only after the menus moved back
        val now = SystemClock.elapsedRealtime()
        if (lastMoveRequestTimes.values.any { now - it < NO_LEAVE_AFTER_MOVE_MS }) {
            return
        }
        // Each panel can sleep on its own, and the screen-off pauses the activities on it
        val displayManager = paused.getSystemService<DisplayManager>() ?: return
        if (listOf(panelId, otherPanelId).any { displayManager.getDisplay(it)?.state != Display.STATE_ON }) {
            return
        }
        // A file picker is another app's activity, in its own task or on top of ours; Home leaves our activity on top of our task
        if (otherAppOpened || hasOtherAppOnTop(paused, taskId)) {
            return
        }
        finishNameActivity()
        startedActivities.filter { !it.isFinishing && it.currentDisplayId == otherPanelId }
            .distinctBy { it.taskId }
            .forEach { it.moveTaskToBack(true) }
    }

    /** Brings the name activity back and refocuses the menus when the last emulator or editor finishes. */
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

    /** Called by [emulator] when its game starts or stops keeping the other screen free, or moves to another display. */
    fun onFreeScreenChanged(emulator: EmulatorActivity) {
        if (emulator.keepsOtherScreenFree) {
            parkOtherTasks(emulator)
        } else if (returnParkedTasks(emulator)) {
            // The game goes on as DS or firmware, so the focus goes back to its display
            runCatching { emulator.getSystemService<ActivityManager>()?.moveTaskToFront(emulator.taskId, 0) }
        }
    }

    /** Moves our tasks visible on a display other than the GBA game's to the back, so that display is free for another app. */
    private fun parkOtherTasks(emulator: EmulatorActivity) {
        val visibleTasks = startedActivities.filter { it.isMenu() && !it.isFinishing }.map { GbaScreenPlacement.VisibleTask(it.taskId, it.currentDisplayId) }
        val taskIds = GbaScreenPlacement.tasksToPark(emulator.taskId, emulator.currentDisplayId, visibleTasks)
        taskIds.forEach { taskId ->
            DebugLog.event { "Task $taskId leaves for the GBA game on display ${emulator.currentDisplayId}" }
            startedActivities.first { it.taskId == taskId }.moveTaskToBack(true)
        }
        parkedTaskIds.addAll(taskIds)
    }

    /** Brings back the tasks [parkOtherTasks] moved, only those still ours; false when there were none. */
    private fun returnParkedTasks(activity: Activity): Boolean {
        if (parkedTaskIds.isEmpty()) {
            return false
        }
        val activityManager = activity.getSystemService<ActivityManager>()
        // getAppTasks() lists only this app's tasks, but can miss one the emulator's task replaced in the recents, which a live activity still shows
        val appTaskIds = activityManager?.appTasks.orEmpty().mapNotNull { runCatching { it.taskInfo?.taskId }.getOrNull() }
        val ownTaskIds = appTaskIds.toSet() + createdActivities.filter { !it.isFinishing }.map { it.taskId }
        GbaScreenPlacement.tasksToReturn(parkedTaskIds, ownTaskIds).forEach { taskId ->
            DebugLog.event { "Task $taskId returns after the GBA game" }
            runCatching { activityManager?.moveTaskToFront(taskId, 0) }
        }
        parkedTaskIds.clear()
        return true
    }

    /** Moves the menu task to the front so the lower panel is the focused display again. */
    private fun moveMenuTaskToFront(activity: Activity) {
        // By task id, as getAppTasks() misses the menu task once the emulator's task has replaced it in the recents.
        runCatching { activity.getSystemService<ActivityManager>()?.moveTaskToFront(menuTaskId, 0) }
    }

    /** Moves the splash of [activity] to [display], or removes it when [display] is null. */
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
    private fun gbaGameKeepsScreenFree() = createdActivities.any { it is EmulatorActivity && !it.isFinishing && it.keepsOtherScreenFree }

    private fun ownerAliveInTask(taskId: Int) = createdActivities.any { it.ownsSecondDisplay() && !it.isFinishing && it.taskId == taskId }

    /** Whether an emulator or a layout editor is started, so it's visible on display 0. */
    private fun ownerStarted() = startedActivities.any { it.ownsSecondDisplay() && !it.isFinishing }

    private fun Activity.ownsSecondDisplay() = this is EmulatorActivity || this is LayoutEditorActivity

    private fun Activity.isMenu() = !ownsSecondDisplay() && this !is DualScreenNameActivity

    private val Activity.currentDisplayId get() = ContextCompat.getDisplayOrDefault(this).displayId

    override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {
        if (activity is EmulatorActivity && parkedTaskIds.isNotEmpty()) {
            outState.putIntArray(KEY_PARKED_TASK_IDS, parkedTaskIds.toIntArray())
        }
    }
}
