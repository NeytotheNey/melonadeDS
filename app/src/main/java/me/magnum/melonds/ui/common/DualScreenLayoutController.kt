package me.magnum.melonds.ui.common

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
import me.magnum.melonds.domain.model.AppIcon
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.isDeviceInUse
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.impl.system.launcherClassName
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.emulator.gbamascot.GbaMascotActivity
import me.magnum.melonds.ui.emulator.model.LaunchArgs
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity
import me.magnum.melonds.ui.romlist.RomListActivity
import javax.inject.Inject
import javax.inject.Singleton

/** Applies the dual-screen layout setting on a device with two built-in panels, and keeps the other screen free of our menus during a GBA game; the mascot there counts as another app. */
@Singleton
class DualScreenLayoutController @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) : Application.ActivityLifecycleCallbacks {

    companion object {
        private const val MOVE_REQUEST_INTERVAL_MS = 1000L

        /** Set while another app's activity (such as the file picker) is open, since it looks like the user left */
        @Volatile
        private var otherAppOpened = false

        /** Call right before the app opens another app's activity (a file picker), so that it doesn't count as leaving the app. */
        fun onOpeningOtherApp() {
            otherAppOpened = true
        }

        /** Wait before deciding the user left: our own transitions resume an activity within a few frames, 500 ms covers slow devices */
        private const val LEAVE_CHECK_DELAY_MS = 500L

        /** A pause or stop right after a menu move is not a leave: Android can bring the menu task over the name activity */
        private const val NO_LEAVE_AFTER_MOVE_MS = 1500L
    }

    private val handler = Handler(Looper.getMainLooper())

    /** Activities that are created and not destroyed yet. */
    private val createdActivities = mutableSetOf<Activity>()
    private val startedActivities = mutableSetOf<Activity>()
    private val resumedActivities = mutableSetOf<Activity>()
    private val presentations = mutableMapOf<Activity, SecondScreenSplashPresentation>()
    private val focusListeners = mutableMapOf<Activity, ViewTreeObserver.OnWindowFocusChangeListener>()
    private val lastMoveRequestTimes = mutableMapOf<Int, Long>()

    /** How many emulators and layout editors were created so far, to see whether one opened since a pause. */
    private var createdOwnerCount = 0

    /** The task of the last menu activity that gained focus on the lower panel, which the upper panel hands the focus back to. */
    private var menuTaskId = -1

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
        if (activity is GbaMascotActivity) {
            return
        }
        createdActivities.add(activity)
        if (activity.ownsSecondDisplay()) {
            createdOwnerCount++
            finishNameActivity()
        }
    }

    override fun onActivityStarted(activity: Activity) {
        if (activity is GbaMascotActivity) {
            return
        }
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
        if (activity is GbaMascotActivity) {
            return
        }
        resumedActivities.add(activity)
        otherAppOpened = false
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
        if (activity is GbaMascotActivity) {
            return
        }
        resumedActivities.remove(activity)
        // The earliest step of a game exit: the name activity covers display 0 before the launcher shows there
        if (activity.ownsSecondDisplay() && activity.isFinishing && (activity as? EmulatorActivity)?.isReplacedByNewGame != true) {
            if (activity is EmulatorActivity) {
                startLibraryAfterGbaGame(activity)
            }
            onOwnerFinishing()
        }
        // Pause comes ~1 s before stop after Home, so the other panel follows sooner
        if (!activity.isFinishing && !activity.isChangingConfigurations) {
            scheduleLeaveCheck(activity)
        }
    }

    override fun onActivityStopped(activity: Activity) {
        if (activity is GbaMascotActivity) {
            return
        }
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
    }

    /** Places the menu [activity] whose window gained focus, and its splash. */
    private fun onFocusGained(activity: Activity) {
        val lowerPanel = getLowerPanel(activity)
        val splashDisplay = when {
            lowerPanel == null -> null
            // A menu opened from the emulator or layout editor (settings, cheats) shares its task, so moving the task would move the game
            ownerAliveInTask(activity.taskId) -> lowerPanel.takeIf { activity.currentDisplayId == Display.DEFAULT_DISPLAY && !gbaGameKeepsScreenFree() }
            // Moving this menu or starting the name activity would cover the menu there and the game under it
            ownerCoveredByMenuOnOtherPanel(activity) -> null
            activity.currentDisplayId != Display.DEFAULT_DISPLAY -> {
                // A game in the background (Home during a game) doesn't own display 0, so only a visible one keeps the name activity away
                if (!ownerStarted()) {
                    showNameActivity(activity)
                }
                null
            }
            ownerStarted() -> lowerPanel.takeIf { activity.currentDisplayId == Display.DEFAULT_DISPLAY && !gbaGameKeepsScreenFree() }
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

        return startMove(activity, intent, lowerPanel.displayId)
    }

    /** Moves the task of [emulator], with its running game, to [displayId]; false when its root is neither the emulator nor the ROM list. */
    fun moveEmulator(emulator: EmulatorActivity, displayId: Int): Boolean {
        // getAppTasks() misses the game's task after a library beside the game closed
        val taskInfo = findAppTaskInfo(emulator, emulator.taskId) ?: findRunningTaskInfo(emulator, emulator.taskId)
        val isEmulatorTaskBase = taskInfo?.baseIntent?.component?.className == EmulatorActivity::class.java.name
        // Without launch arguments onNewIntent() ignores the start, which then only moves the task
        val intent = if (isEmulatorTaskBase) Intent(emulator, EmulatorActivity::class.java) else getMoveIntent(emulator)
        if (intent == null) {
            DebugLog.warn("DualScreenLayout", "No way to move the game in task ${emulator.taskId}")
            return false
        }
        return startMove(emulator, intent, displayId)
    }

    private fun startMove(activity: Activity, moveIntent: Intent, displayId: Int): Boolean {
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle()
        // The start throws if the display went away in the meantime
        return runCatching { activity.startActivity(moveIntent, options) }
            .onFailure { DebugLog.warn("DualScreenLayout", "Could not move a task to display $displayId", it) }
            .isSuccess
    }

    /** Returns an intent that moves the task of [activity] unchanged, or null when its root is not the ROM list. */
    private fun getMoveIntent(activity: Activity): Intent? {
        val taskId = activity.taskId
        val taskInfo = findAppTaskInfo(activity, taskId)

        if (taskInfo == null) {
            // Android compares the target of the launcher's alias, so it takes this for the task's base intent and moves that task unchanged
            if (createdActivities.none { it is RomListActivity && it.taskId == taskId }) {
                return null
            }
            return Intent.makeMainActivity(ComponentName(activity, RomListActivity::class.java))
                .addCategory(Intent.CATEGORY_LAUNCHER)
                .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        }

        // A task started from the launcher has the icon's alias in its base intent
        val libraryClassNames = AppIcon.entries.map { it.launcherClassName } + RomListActivity::class.java.name
        if (taskInfo.baseIntent.component?.className !in libraryClassNames) {
            return null
        }
        // The flags of the base intent (such as CLEAR_TASK) could clear the task, and a frontend's VIEW intent would start the ROM again
        return Intent(taskInfo.baseIntent).setFlags(Intent.FLAG_ACTIVITY_NEW_TASK).apply {
            // Android matches the task by the alias's target too, and the alias itself may be off by now
            component = ComponentName(activity, RomListActivity::class.java)
            // All extras go (task matching ignores them): the library takes the ended game only at its own start, and removing one alone would unparcel the rest, which throws before Android 13 for another app's class
            replaceExtras(null as Bundle?)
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

    /** Returns the task from getRunningTasks(), which sees tasks getAppTasks() misses. */
    @Suppress("DEPRECATION")
    private fun findRunningTaskInfo(activity: Activity, taskId: Int): ActivityManager.RunningTaskInfo? {
        return activity.getSystemService<ActivityManager>()?.getRunningTasks(Int.MAX_VALUE)?.firstOrNull { it.taskId == taskId }
    }

    /** Whether another app's activity is on top of task [taskId]. */
    private fun hasOtherAppOnTop(activity: Activity, taskId: Int): Boolean {
        val topPackage = findRunningTaskInfo(activity, taskId)?.topActivity?.packageName ?: return false
        return topPackage != activity.packageName
    }

    /** Checks after [LEAVE_CHECK_DELAY_MS] whether the user left the app from the panel of [activity]. */
    private fun scheduleLeaveCheck(activity: Activity) {
        // A GBA game leaves the other screen to other apps; a check queued now could fire after a switch to DS and hide that game
        val gbaGame = getGbaGame()
        if (gbaGame != null) {
            // Settings and Cheats opened from the game are in its task
            if (activity.taskId == gbaGame.taskId) {
                // Now, since Home can send both screens to the launcher
                val wasMascotCovered = gbaGame.isMascotCovered()
                // A panel can still read as on more than 700 ms after sleep paused its activities (seen on the Duo)
                val wasDeviceInUse = activity.isDeviceInUse()
                handler.postDelayed({ reportGameLeft(gbaGame, wasDeviceInUse, wasMascotCovered) }, LEAVE_CHECK_DELAY_MS)
            }
            return
        }
        val lowerPanel = getLowerPanel(activity) ?: return
        val panelId = activity.currentDisplayId
        val otherPanelId = if (panelId == Display.DEFAULT_DISPLAY) lowerPanel.displayId else Display.DEFAULT_DISPLAY
        val taskId = activity.taskId
        val ownerCount = createdOwnerCount
        handler.postDelayed({
            // The app closed the activity (an outside start removes the library's task) or opened a game or editor, so the user did not leave
            if (activity in createdActivities && createdOwnerCount == ownerCount) {
                leaveIfUserLeftFromPanel(activity, taskId, panelId, otherPanelId)
            }
        }, LEAVE_CHECK_DELAY_MS)
    }

    /** Tells [emulator] when the player left its GBA game for the launcher or another app. */
    private fun reportGameLeft(emulator: EmulatorActivity, wasDeviceInUse: Boolean, wasMascotCovered: Boolean) {
        if (emulator !in createdActivities || emulator.isFinishing) {
            return
        }
        val isLeft = GbaScreenPlacement.isGameLeft(
            isTaskResumed = isTaskResumed(emulator.taskId),
            wasDeviceInUse = wasDeviceInUse,
            isPanelOn = emulator.getSystemService<DisplayManager>()?.getDisplay(emulator.currentDisplayId)?.state == Display.STATE_ON,
            isOtherAppOpened = otherAppOpened || hasOtherAppOnTop(emulator, emulator.taskId),
        )
        if (isLeft) {
            emulator.onGameLeft(wasMascotCovered)
        }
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
        DebugLog.event { "The user left the app from display $panelId, so it leaves display $otherPanelId too" }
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
        // A library opened beside a GBA game on the bottom panel is visible on display 0 and gains no focus when the game goes
        startedActivities.filter { it.isMenu() && it.currentDisplayId == Display.DEFAULT_DISPLAY }.forEach(::onFocusGained)
        // A library the player opened beside a GBA game (which may have switched to DS since) never took the focus step that records its task
        val menu = createdActivities.lastOrNull { it.isMenu() && it.taskId == menuTaskId && !it.isFinishing }
            ?: createdActivities.lastOrNull { it.isMenu() && !it.isFinishing && it.currentDisplayId != Display.DEFAULT_DISPLAY }?.also { menuTaskId = it.taskId }
            ?: return
        if (menu.currentDisplayId == Display.DEFAULT_DISPLAY || getLowerPanel(menu) == null) {
            return
        }
        startNameActivity(menu)
        moveMenuTaskToFront(menu)
    }

    /** Called by [emulator] while started when its game starts or stops keeping the other screen free, or moves to another display. */
    fun onFreeScreenChanged(emulator: EmulatorActivity) {
        if (!emulator.keepsOtherScreenFree) {
            return
        }
        // A layout editor holds unsaved edits, and shortcut setup runs in the launcher's task, which is not ours to close
        val visibleTasks = startedActivities.filter { it.isMenu() && !it.isFinishing }.map {
            GbaScreenPlacement.VisibleTask(it.taskId, it.currentDisplayId, canClose = isOwnTask(it.taskId) && !ownerAliveInTask(it.taskId))
        }
        GbaScreenPlacement.tasksToClose(emulator.taskId, emulator.currentDisplayId, visibleTasks).forEach { taskId ->
            DebugLog.event { "Task $taskId closes for the GBA game on display ${emulator.currentDisplayId}" }
            startedActivities.first { it.taskId == taskId }.finishAndRemoveTask()
        }
    }

    /** The display of the GBA game in task [taskId] that keeps the other screen free, or null when there is none. */
    fun getGbaGameDisplayIdInTask(taskId: Int) = createdActivities.lastOrNull { it is EmulatorActivity && !it.isFinishing && it.taskId == taskId && it.keepsOtherScreenFree }?.currentDisplayId

    /** Whether a screen of ours other than the game's is visible on display [displayId], such as Settings in a library beside a GBA game. */
    fun hasScreenBesideGame(displayId: Int) = startedActivities.any { (it.isMenu() || it is LayoutEditorActivity) && !it.isFinishing && it.currentDisplayId == displayId }

    /** The task of a library that is created, not finishing and on display [displayId], or null when there is none. */
    fun getLibraryTaskIdOnDisplay(displayId: Int) = createdActivities.lastOrNull { it is RomListActivity && !it.isFinishing && it.currentDisplayId == displayId }?.taskId

    /** The display of the emulator that is created and not finishing, which a new start reaches through onNewIntent(), or null when there is none. */
    fun getLiveEmulatorDisplayId() = getLiveEmulator()?.currentDisplayId

    /** The emulator that is created and not finishing, other than [except]. */
    fun getLiveEmulator(except: Activity? = null) = createdActivities.lastOrNull { it is EmulatorActivity && !it.isFinishing && it !== except } as EmulatorActivity?

    /** Opens the library again, as the app icon does, when a GBA game started from it exits with nothing of ours under it. */
    private fun startLibraryAfterGbaGame(emulator: EmulatorActivity) {
        // One hidden on the other screen, such as under the companion app, comes back with the start below
        val isLibraryInReach = createdActivities.any { library ->
            // ROM details or Settings can cover the library in its own task
            val isTaskVisible = startedActivities.any { it.taskId == library.taskId }
            library is RomListActivity && !library.isFinishing && (isTaskVisible || library.currentDisplayId == emulator.currentDisplayId)
        }
        val startedFromLibrary = emulator.intent?.getBooleanExtra(EmulatorActivity.KEY_FROM_LIBRARY, false) == true
        // Not isTaskRoot: a finishing activity is never its task's root
        val hasOursUnderGame = createdActivities.any { it !== emulator && it.taskId == emulator.taskId && !it.isFinishing }
        if (!GbaScreenPlacement.opensLibraryAtExit(emulator.keepsOtherScreenFree, startedFromLibrary, hasOursUnderGame, isLibraryInReach)) {
            return
        }
        DebugLog.event { "Library opens after the GBA game" }
        // The launcher's intent brings back a library task that still exists instead of adding a second one
        val intent = Intent.makeMainActivity(ComponentName(emulator, RomListActivity::class.java))
            .addCategory(Intent.CATEGORY_LAUNCHER)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        // The library closed for the game and kept nothing, so it has to be told where the focus was; Android ignores extras when it looks for the task
        val endedGame = emulator.intent?.let { LaunchArgs.fromIntent(it) } as? LaunchArgs.RomObject
        endedGame?.let { intent.putExtra(RomListActivity.KEY_ENDED_GAME, it.rom.uri.toString()) }
        // Display 0, as from the launcher; with the dual-screen layout on, onFocusGained() then moves it to the lower panel
        val options = ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle()
        runCatching { emulator.startActivity(intent, options) }.onFailure { DebugLog.warn("DualScreenLayout", "Could not open the library", it) }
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

        val newPresentation = SecondScreenSplashPresentation(activity, display, settingsRepository)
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

    /** Whether the app was left with no game, layout editor or file picker open, so that closing its tasks loses nothing. */
    fun canCloseTasks() = startedActivities.isEmpty() && !ownerAlive() && !otherAppOpened

    /** Whether an emulator or a layout editor is created and not finishing. */
    private fun ownerAlive() = createdActivities.any { it.ownsSecondDisplay() && !it.isFinishing }

    /** The GBA game that is created and not finishing, and so keeps the other screen free for other apps. */
    private fun getGbaGame() = createdActivities.lastOrNull { it is EmulatorActivity && !it.isFinishing && it.keepsOtherScreenFree } as EmulatorActivity?

    private fun gbaGameKeepsScreenFree() = getGbaGame() != null

    /** Whether one of our activities in task [taskId] is resumed. */
    fun isTaskResumed(taskId: Int) = resumedActivities.any { it.taskId == taskId }

    /** Whether the root of task [taskId] is one of our activities. */
    private fun isOwnTask(taskId: Int) = createdActivities.any { it.taskId == taskId && it.isTaskRoot }

    /** Whether an emulator or a layout editor is created, not finishing, and in the task [taskId]. */
    private fun ownerAliveInTask(taskId: Int) = createdActivities.any { it.ownsSecondDisplay() && !it.isFinishing && it.taskId == taskId }

    /** Whether an emulator or a layout editor is started, so it's visible (on display 0, or on its own display for a GBA game). */
    private fun ownerStarted() = startedActivities.any { it.ownsSecondDisplay() && !it.isFinishing }

    /** Whether a menu opened from a game or layout editor covers it on the panel without [activity]; one that finishes counts until the owner is back. */
    private fun ownerCoveredByMenuOnOtherPanel(activity: Activity) = startedActivities.any {
        it.isMenu() && it.currentDisplayId != activity.currentDisplayId && ownerAliveInTask(it.taskId)
    }

    private fun Activity.ownsSecondDisplay() = this is EmulatorActivity || this is LayoutEditorActivity

    private fun Activity.isMenu() = !ownsSecondDisplay() && this !is DualScreenNameActivity

    private val Activity.currentDisplayId get() = ContextCompat.getDisplayOrDefault(this).displayId

    override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
}
