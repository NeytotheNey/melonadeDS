package me.magnum.melonds.ui.layouteditor

import android.annotation.SuppressLint
import android.app.Presentation
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.os.Build
import android.util.TypedValue
import android.view.Display
import android.window.OnBackInvokedDispatcher
import androidx.activity.result.ActivityResultRegistryOwner
import androidx.appcompat.view.ContextThemeWrapper
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ViewModelStoreOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.lifecycle.setViewTreeViewModelStoreOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import me.magnum.melonds.ui.layouteditor.model.ScreenEditorState
import me.magnum.melonds.ui.theme.copyTerminalAccent

class ExternalLayoutEditorPresentation(
    context: Context,
    display: Display,
    private val layoutEditorManagerListener: LayoutEditorManagerView.LayoutEditorManagerListener,
    savedState: ScreenEditorState? = null,
) : Presentation(context, display) {

    /** Wraps the presentation's context so its views reach an ActivityResultRegistryOwner; the theme comes from its resources. */
    private class PresentationContextWrapper(
        activityContext: Context,
        presentationContext: Context,
    ) : ContextThemeWrapper(presentationContext, R.style.EmulatorTheme), ActivityResultRegistryOwner by (activityContext as ActivityResultRegistryOwner) {

        init {
            // The presentation's resources don't get the app's night mode, which AppCompat only applies to the activity
            applyOverrideConfiguration(Configuration().apply { uiMode = activityContext.resources.configuration.uiMode })
            theme.copyTerminalAccent(activityContext.theme)
            // Same check as MelonTheme: the dynamic colors overlay is on the activity's theme only if it was applied at its creation
            val typedValue = TypedValue()
            if (activityContext.theme.resolveAttribute(R.attr.melonDynamicColorsApplied, typedValue, true) && typedValue.data != 0) {
                theme.applyStyle(R.style.ThemeOverlay_MelonDS_DynamicColors, true)
            }
        }
    }

    val layoutEditorManager = LayoutEditorManagerView(
        layoutTarget = LayoutTarget.SECONDARY_SCREEN,
        // A GBA layout has no second display
        system = RomSystem.DS,
        initialEditorState = savedState,
        context = PresentationContextWrapper(context, this.context),
        attrs = null,
    )

    init {
        setCancelable(false)

        (context as? LifecycleOwner)?.let { owner ->
            layoutEditorManager.setViewTreeLifecycleOwner(owner)
        }
        (context as? ViewModelStoreOwner)?.let { owner ->
            layoutEditorManager.setViewTreeViewModelStoreOwner(owner)
        }
        (context as? SavedStateRegistryOwner)?.let { owner ->
            layoutEditorManager.setViewTreeSavedStateRegistryOwner(owner)
        }

        layoutEditorManager.apply {
            listener = layoutEditorManagerListener
            setBackgroundColor(Color.BLACK)
            layoutEditorView.setLayoutComponentViewBuilderFactory(EditorLayoutComponentViewBuilderFactory(RomSystem.DS))
        }
        setContentView(layoutEditorManager)

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT) {
                layoutEditorManager.handleBackNavigation()
            }
        }
    }

    @SuppressLint("GestureBackNavigation")
    @Deprecated("Should use onBackInvokedDispatcher instead, but it's not available on older API versions")
    override fun onBackPressed() {
        layoutEditorManager.handleBackNavigation()
    }

    fun instantiateLayout(layout: UILayout, controllerStyle: ControllerStyle) {
        layoutEditorManager.layoutEditorView.controllerStyle = controllerStyle
        layoutEditorManager.layoutEditorView.instantiateLayout(layout, LayoutTarget.SECONDARY_SCREEN)
    }

    fun saveEditorState(): ScreenEditorState {
        return layoutEditorManager.saveEditorState()
    }
}