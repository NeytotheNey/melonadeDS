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
import com.squareup.picasso.Picasso
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import me.magnum.melonds.ui.layouteditor.model.ScreenEditorState

class ExternalLayoutEditorPresentation(
    picasso: Picasso,
    context: Context,
    display: Display,
    private val layoutEditorManagerListener: LayoutEditorManagerView.LayoutEditorManagerListener,
    savedState: ScreenEditorState? = null,
) : Presentation(context, display) {

    /**
     * Wraps the presentation's context to allow views displayed in the presentation to access a [ActivityResultRegistryOwner].
     *
     * The theme is built from resource ids on the presentation's own resources. Reusing the activity's theme object breaks dialogs: they copy it
     * into a theme of these resources (another AssetManager), and the copy loses the app's attributes.
     */
    private class PresentationContextWrapper(
        activityContext: Context,
        presentationContext: Context,
    ) : ContextThemeWrapper(presentationContext, R.style.EmulatorTheme), ActivityResultRegistryOwner by (activityContext as ActivityResultRegistryOwner) {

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

    val layoutEditorManager = LayoutEditorManagerView(
        layoutTarget = LayoutTarget.SECONDARY_SCREEN,
        picasso = picasso,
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
            layoutEditorView.setLayoutComponentViewBuilderFactory(EditorLayoutComponentViewBuilderFactory())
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