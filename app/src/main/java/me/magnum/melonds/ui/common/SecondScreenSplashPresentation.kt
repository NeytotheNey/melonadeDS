package me.magnum.melonds.ui.common

import android.app.Activity
import android.app.Presentation
import android.os.Bundle
import android.view.Display
import android.view.WindowManager
import me.magnum.melonds.domain.repositories.SettingsRepository

/** Shows the app name on the lower panel while [activity] is visible on display 0, so it does not show the launcher. */
class SecondScreenSplashPresentation(
    activity: Activity,
    display: Display,
    private val settingsRepository: SettingsRepository,
) : Presentation(activity, display) {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Input stays on the activity's display
        window?.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)

        setContentView(AppNameView(context, settingsRepository))
    }
}
