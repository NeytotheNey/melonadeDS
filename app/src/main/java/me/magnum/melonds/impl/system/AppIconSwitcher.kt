package me.magnum.melonds.impl.system

import android.content.ComponentName
import android.content.Context
import android.content.pm.PackageManager
import dagger.hilt.android.qualifiers.ApplicationContext
import me.magnum.melonds.domain.model.AppIcon
import me.magnum.melonds.impl.diagnostics.DebugLog
import javax.inject.Inject

/** Turns on the launcher entry (an activity-alias in the manifest) of one [AppIcon] and turns off the others. */
class AppIconSwitcher @Inject constructor(@ApplicationContext private val context: Context) {

    /** Slow; Android also closes the tasks that were started from an entry this turns off. */
    fun show(icon: AppIcon) {
        runCatching {
            // On before off, so that a failure in between can't leave the app without an icon
            setEnabled(icon, true)
            (AppIcon.entries - icon).forEach { setEnabled(it, false) }
        }.onFailure { DebugLog.warn("AppIconSwitcher", "Could not change the app icon to $icon", it) }
    }

    private fun setEnabled(icon: AppIcon, enabled: Boolean) {
        val component = ComponentName(context.packageName, icon.launcherClassName)
        val state = context.packageManager.getComponentEnabledSetting(component)
        val isEnabled = when (state) {
            // The manifest turns on only this one
            PackageManager.COMPONENT_ENABLED_STATE_DEFAULT -> icon == AppIcon.MELON
            else -> state == PackageManager.COMPONENT_ENABLED_STATE_ENABLED
        }
        if (isEnabled != enabled) {
            val newState = if (enabled) PackageManager.COMPONENT_ENABLED_STATE_ENABLED else PackageManager.COMPONENT_ENABLED_STATE_DISABLED
            context.packageManager.setComponentEnabledSetting(component, newState, PackageManager.DONT_KILL_APP)
        }
    }
}

/** The manifest name of the icon's launcher entry. */
val AppIcon.launcherClassName
    get() = when (this) {
        AppIcon.MELON -> "me.magnum.melonds.ui.romlist.MelonIconActivity"
        AppIcon.BLACK -> "me.magnum.melonds.ui.romlist.BlackIconActivity"
    }
