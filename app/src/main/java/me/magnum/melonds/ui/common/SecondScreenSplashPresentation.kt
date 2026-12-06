package me.magnum.melonds.ui.common

import android.app.Activity
import android.app.Presentation
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.os.Bundle
import android.util.TypedValue
import android.view.Display
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import android.widget.TextView
import androidx.appcompat.view.ContextThemeWrapper
import com.google.android.material.color.MaterialColors
import me.magnum.melonds.R

/**
 * Shows the app name on the lower panel of a dual-screen device while [activity] is visible on display 0, so that panel doesn't show the
 * launcher. DualScreenLayoutController uses it for menu activities that can't move to the lower panel, such as Settings opened from a game.
 */
class SecondScreenSplashPresentation(
    private val activity: Activity,
    display: Display,
) : Presentation(activity, display) {

    /**
     * The theme is built from resource ids on the presentation's own resources, like in ExternalLayoutEditorPresentation. Reusing the activity's
     * theme object breaks: the presentation's resources use another AssetManager.
     */
    private class PresentationContextWrapper(
        activityContext: Context,
        presentationContext: Context,
    ) : ContextThemeWrapper(presentationContext, R.style.Base_AppTheme) {

        init {
            // The presentation's resources don't get the app's night mode, which AppCompat only applies to the activity
            applyOverrideConfiguration(Configuration().apply { uiMode = activityContext.resources.configuration.uiMode })
            // Same check as MelonTheme: the dynamic colors overlay is on the activity's theme only if it was applied at its creation
            val typedValue = TypedValue()
            if (activityContext.theme.resolveAttribute(R.attr.melonDynamicColorsApplied, typedValue, true) && typedValue.data != 0) {
                theme.applyStyle(R.style.ThemeOverlay_MelonDS_DynamicColors, true)
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Input stays on the activity's display
        window?.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)

        setContentView(createAppNameView(PresentationContextWrapper(activity, context)))
    }
}

/**
 * The app name in the middle of the screen, in the on-surface color on the surface color of [themedContext]'s theme.
 */
fun createAppNameView(themedContext: Context): View {
    return TextView(themedContext).apply {
        text = themedContext.getString(R.string.app_name)
        gravity = Gravity.CENTER
        setTextAppearance(com.google.android.material.R.style.TextAppearance_Material3_DisplayMedium)
        setTextColor(MaterialColors.getColor(themedContext, com.google.android.material.R.attr.colorOnSurface, Color.WHITE))
        setBackgroundColor(MaterialColors.getColor(themedContext, com.google.android.material.R.attr.colorSurface, Color.BLACK))
    }
}
