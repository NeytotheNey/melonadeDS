package me.magnum.melonds.ui.emulator.render

import android.annotation.SuppressLint
import android.app.Presentation
import android.content.Context
import android.graphics.Color
import android.view.Display
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.compose.runtime.Composable
import androidx.compose.runtime.mutableStateOf
import androidx.compose.ui.platform.ComposeView
import androidx.core.view.isVisible
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ViewModelStoreOwner
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.lifecycle.setViewTreeViewModelStoreOwner
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.extensions.cancelTouches
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift
import me.magnum.melonds.ui.emulator.DSRenderer
import me.magnum.melonds.ui.emulator.EmulatorSurfaceView
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.model.RuntimeInputLayoutConfiguration
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayView
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget

class ExternalPresentation(
    context: Context,
    display: Display,
    private val frameRenderCoordinator: FrameRenderCoordinator,
) : Presentation(context, display) {

    val layoutView = RuntimeLayoutView(context)
    // Shown by PerformanceOverlayController when the overlay's screen is on this display
    val performanceOverlayView = PerformanceOverlayView(context)
    private val container = FrameLayout(context)
    private val pauseOverlay = View(context)
    // The pause menu when it's shown on this display, drawn over everything else, with this display's density and configuration
    private val menuLayer = ComposeView(this.context)
    // The launch card's part on this display, only while a game loads
    private var launchLayer: ComposeView? = null
    private val menuContent = mutableStateOf<(@Composable () -> Unit)?>(null)
    private val emulatorRenderer: DSRenderer
    val surfaceView: EmulatorSurfaceView

    init {
        window?.setFlags(
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
        )

        val layoutChangeListener = View.OnLayoutChangeListener { _, _, _, _, _, _, _, _, _ ->
            updateRendererScreenAreas()
        }

        container.addOnLayoutChangeListener(layoutChangeListener)
        emulatorRenderer = DSRenderer(context).also {
            surfaceView = createSurfaceView(it)
        }
        // Touches on this display go where its own renderer draws the bottom screen
        layoutView.setFrameWidthProvider { emulatorRenderer.frameShownTopScreenWidth }
        layoutView.setWideWindowProvider { emulatorRenderer.frameWideWindow }
        layoutView.setFrameLayoutProvider { emulatorRenderer.frameLayout }

        container.addView(surfaceView)
        container.addView(layoutView)
        // Left, not start: PerformanceOverlayController moves it by translation from the left edge, like the layout view's LTR coordinates
        @SuppressLint("RtlHardcoded")
        val overlayGravity = Gravity.TOP or Gravity.LEFT
        container.addView(performanceOverlayView, FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT, overlayGravity))
        container.addView(pauseOverlay)
        container.addView(menuLayer)
        menuLayer.isVisible = false
        menuLayer.setContent {
            menuContent.value?.invoke()
        }

        pauseOverlay.apply {
            setBackgroundColor(Color.BLACK)
            alpha = 0.6f
            isVisible = false
            setOnClickListener {
                // Takes the clicks so they don't reach the views under it
            }
        }

        frameRenderCoordinator.addSurface(surfaceView)

        (context as? LifecycleOwner)?.let { owner ->
            container.setViewTreeLifecycleOwner(owner)
        }
        (context as? ViewModelStoreOwner)?.let { owner ->
            container.setViewTreeViewModelStoreOwner(owner)
        }
        (context as? SavedStateRegistryOwner)?.let { owner ->
            container.setViewTreeSavedStateRegistryOwner(owner)
        }

        setContentView(container)
    }

    fun swapScreens() {
        layoutView.swapScreens()
        updateRendererScreenAreas()
    }

    fun updateRendererScreenAreas() {
        val touchScreenArea = layoutView.applyScreenAreasTo(emulatorRenderer)
        // Not on the layout view, which sets its own for the controls, nor on the window, which throws before the presentation is shown
        container.systemGestureExclusionRects = touchScreenArea
    }

    fun setPauseOverlayVisibility(visible: Boolean) {
        pauseOverlay.isVisible = visible
        layoutView.areControlsKeptFromBackGesture = !visible
    }

    /** Shows [content] full screen over this display's screens, or nothing when null; the window stays non-focusable, so the caller forwards keys. */
    fun setMenuContent(content: (@Composable () -> Unit)?) {
        menuContent.value = content
        menuLayer.isVisible = content != null
    }

    /** Shows [content] over this display's screens but under the menu, or removes it when null; touches go through it. */
    fun setLaunchContent(content: (@Composable () -> Unit)?) {
        launchLayer?.let { container.removeView(it) }
        launchLayer = content?.let {
            ComposeView(context).apply { setContent(it) }
        }
        launchLayer?.let { container.addView(it, container.indexOfChild(menuLayer)) }
    }

    /** Ends any touch in progress on this display, so a held button or drag stops when something covers it. */
    fun cancelTouches() {
        container.cancelTouches()
    }

    private fun createSurfaceView(renderer: EmulatorRenderer): EmulatorSurfaceView {
        return EmulatorSurfaceView(context).apply {
            setRenderer(renderer)
            isFocusable = false
            isFocusableInTouchMode = false
        }
    }

    fun updateLayout(layoutConfiguration: RuntimeInputLayoutConfiguration) {
        layoutView.instantiateLayout(layoutConfiguration, LayoutTarget.SECONDARY_SCREEN)
        updateRendererScreenAreas()
    }

    fun updateRendererConfiguration(newRendererConfiguration: RuntimeRendererConfiguration?) {
        surfaceView.updateRendererConfiguration(newRendererConfiguration)
    }

    fun updateTiltShift(tiltShift: TiltShift?) {
        emulatorRenderer.tiltShift = tiltShift
    }

    fun updateBloom(bloom: Bloom?) {
        emulatorRenderer.bloom = bloom
    }

    fun updateDepthOfField(depthOfField: DepthOfField?) {
        emulatorRenderer.depthOfField = depthOfField
    }

    fun updateShade(shade: Shade?) {
        emulatorRenderer.shade = shade
    }

    fun updateSun(sun: Sun?) {
        emulatorRenderer.sun = sun
    }

    override fun onStop() {
        super.onStop()
        // A presentation is only stopped when it's dismissed, and it's never shown again
        frameRenderCoordinator.removeSurface(surfaceView, releaseRenderer = true)
    }

    fun updateBackground(background: RuntimeBackground) {
        emulatorRenderer.setBackground(background)
    }
}