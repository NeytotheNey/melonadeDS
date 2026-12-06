package me.magnum.melonds.impl.system

import android.app.Activity
import android.app.Application
import android.os.Bundle
import android.view.Display
import android.view.ViewTreeObserver
import androidx.core.content.ContextCompat
import kotlinx.coroutines.DelicateCoroutinesApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.GlobalScope
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.ui.common.SecondScreenSplashPresentation
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.layouteditor.LayoutEditorActivity
import javax.inject.Inject

/**
 * Shows [SecondScreenSplashPresentation] on the second built-in panel while an app activity is started, when the setting is on.
 *
 * The splash is placed when the activity's window gains focus. When Android moves an existing task to another display, the activity isn't
 * recreated and it still reports the old display at its start; the move is applied before its window gains focus. The next activity gains
 * focus before the previous one stops, so the presentations overlap and the launcher doesn't show between activities. The emulator and the
 * layout editor are left out, because they use the second display themselves.
 */
class SecondScreenSplashController @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) : Application.ActivityLifecycleCallbacks {

    private val startedActivities = mutableSetOf<Activity>()
    private val presentations = mutableMapOf<Activity, SecondScreenSplashPresentation>()
    private val focusListeners = mutableMapOf<Activity, ViewTreeObserver.OnWindowFocusChangeListener>()

    @OptIn(DelicateCoroutinesApi::class)
    fun register(application: Application) {
        application.registerActivityLifecycleCallbacks(this)

        // The setting is changed from the settings screen, which is visible, so apply it to the started activities at once
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeSecondScreenSplashEnabled().distinctUntilChanged().collect {
                startedActivities.toList().forEach(::update)
            }
        }
    }

    override fun onActivityStarted(activity: Activity) {
        startedActivities.add(activity)
        if (activity.ownsSecondDisplay()) {
            // The emulator adds its presentation only once, so a splash shown by an activity it opened (cheats, settings) would stay above it
            presentations.keys.toList().forEach(::dismiss)
            return
        }
        // Focus loss is ignored: dialogs, menus and the notification shade take the focus while the activity stays visible
        val listener = ViewTreeObserver.OnWindowFocusChangeListener { hasFocus -> if (hasFocus) update(activity) }
        focusListeners[activity] = listener
        activity.window.decorView.viewTreeObserver.addOnWindowFocusChangeListener(listener)
    }

    override fun onActivityStopped(activity: Activity) {
        startedActivities.remove(activity)
        focusListeners.remove(activity)?.let { activity.window.decorView.viewTreeObserver.removeOnWindowFocusChangeListener(it) }
        dismiss(activity)
    }

    /**
     * Moves the activity's splash to the display it should be on now, or removes it if there's none.
     */
    private fun update(activity: Activity) {
        val targetDisplay = getTargetDisplay(activity)
        val presentation = presentations[activity]
        if (presentation != null && presentation.display.displayId == targetDisplay?.displayId) {
            return
        }

        dismiss(activity)
        if (targetDisplay == null) {
            return
        }

        val newPresentation = SecondScreenSplashPresentation(activity, targetDisplay)
        // show() throws if the display went away in the meantime
        if (runCatching { newPresentation.show() }.isSuccess) {
            presentations[activity] = newPresentation
            // A presentation cancels itself when its display goes away; forget it so a later focus can show it again
            newPresentation.setOnDismissListener { presentations.remove(activity, newPresentation) }
        }
    }

    private fun getTargetDisplay(activity: Activity): Display? {
        if (!settingsRepository.isSecondScreenSplashEnabled() || activity.ownsSecondDisplay()) {
            return null
        }

        // The activity's display is updated in the same step as its decor view's display when Android moves it to another display
        val secondaryDisplay = secondaryDisplaySelector.getSecondaryDisplay(activity) ?: return null
        val displays = deviceLayoutDisplayMapper.mapDisplaysToLayoutDisplays(ContextCompat.getDisplayOrDefault(activity), secondaryDisplay)
        if (displays.mainScreenDisplay.type != LayoutDisplay.Type.BUILT_IN || displays.secondaryScreenDisplay?.type != LayoutDisplay.Type.BUILT_IN) {
            return null
        }
        return secondaryDisplay
    }

    private fun dismiss(activity: Activity) {
        presentations.remove(activity)?.dismiss()
    }

    private fun Activity.ownsSecondDisplay() = this is EmulatorActivity || this is LayoutEditorActivity

    override fun onActivityCreated(activity: Activity, savedInstanceState: Bundle?) {}
    override fun onActivityResumed(activity: Activity) {}
    override fun onActivityPaused(activity: Activity) {}
    override fun onActivitySaveInstanceState(activity: Activity, outState: Bundle) {}
    override fun onActivityDestroyed(activity: Activity) {}
}
