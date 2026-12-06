package me.magnum.melonds.impl.system

import android.app.Activity
import android.app.Application
import android.os.Bundle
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
 * It follows start and stop rather than resume and pause: the next activity starts before the previous one stops, so the presentations overlap
 * and the launcher doesn't show between activities. The emulator and the layout editor are left out, because they use the second display themselves.
 */
class SecondScreenSplashController @Inject constructor(
    private val settingsRepository: SettingsRepository,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
) : Application.ActivityLifecycleCallbacks {

    private val startedActivities = mutableSetOf<Activity>()
    private val presentations = mutableMapOf<Activity, SecondScreenSplashPresentation>()

    @OptIn(DelicateCoroutinesApi::class)
    fun register(application: Application) {
        application.registerActivityLifecycleCallbacks(this)

        // The setting is changed from the settings screen, which is visible, so apply it to the started activities at once
        GlobalScope.launch(Dispatchers.Main) {
            settingsRepository.observeSecondScreenSplashEnabled().distinctUntilChanged().collect { enabled ->
                startedActivities.toList().forEach { if (enabled) showIfNeeded(it) else dismiss(it) }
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
        showIfNeeded(activity)
    }

    override fun onActivityStopped(activity: Activity) {
        startedActivities.remove(activity)
        dismiss(activity)
    }

    private fun showIfNeeded(activity: Activity) {
        if (activity in presentations || !settingsRepository.isSecondScreenSplashEnabled()) {
            return
        }
        if (activity.ownsSecondDisplay()) {
            return
        }

        val secondaryDisplay = secondaryDisplaySelector.getSecondaryDisplay(activity) ?: return
        val displays = deviceLayoutDisplayMapper.mapDisplaysToLayoutDisplays(ContextCompat.getDisplayOrDefault(activity), secondaryDisplay)
        if (displays.mainScreenDisplay.type != LayoutDisplay.Type.BUILT_IN || displays.secondaryScreenDisplay?.type != LayoutDisplay.Type.BUILT_IN) {
            return
        }

        val presentation = SecondScreenSplashPresentation(activity, secondaryDisplay)
        // show() throws if the display went away in the meantime
        if (runCatching { presentation.show() }.isSuccess) {
            presentations[activity] = presentation
            // A presentation cancels itself when its display goes away; forget it so a later start can show it again
            presentation.setOnDismissListener { presentations.remove(activity, presentation) }
        }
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
