package me.magnum.melonds.ui.emulator.overlay

import android.content.Context
import android.util.TypedValue
import android.view.View
import androidx.core.graphics.Insets
import androidx.core.view.isGone
import androidx.core.view.isVisible
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.render.ExternalPresentation
import kotlin.math.roundToInt

/** Shows the performance overlay over the chosen DS screen while a game runs, on the main display or the external one; main thread only. */
internal class PerformanceOverlayController(
    private val context: Context,
    private val mainOverlayView: PerformanceOverlayView,
    private val mainLayoutView: RuntimeLayoutView,
    private val fpsProvider: () -> Float,
) {

    private class Host(val overlayView: PerformanceOverlayView, val layoutView: RuntimeLayoutView, val isMainDisplay: Boolean)

    private val mainHost = Host(mainOverlayView, mainLayoutView, isMainDisplay = true)
    private var externalHost: Host? = null
    private val placementListener = View.OnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> updatePlacement() }
    private val marginPx = dp(6f)
    private val gapPx = dp(PerformanceOverlayText.ITEM_GAP_DP)
    private val barRoomMinWidthPx = dp(96f)
    private val barRoomMinHeightPx = dp(32f)

    private var settings: PerformanceOverlaySettings? = null
    private var isGameRunning = false
    private var isResumed = false
    private var areMenusOpen = false
    // A GBA game's layout can leave a bar above the picture, which holds the overlay off the picture
    private var usesBarAboveScreen = false
    // The cutout and status bar on the main display, which the overlay keeps clear of
    private var safeInsets = Insets.NONE

    private var sampler: PerformanceOverlaySampler? = null
    private var sampledConfig: PerformanceOverlaySampler.Config? = null
    private var overlayText: CharSequence? = null
    private var frameTimesMs: FloatArray? = null

    init {
        mainLayoutView.addOnLayoutChangeListener(placementListener)
        mainOverlayView.addOnLayoutChangeListener(placementListener)
    }

    fun applySettings(settings: PerformanceOverlaySettings) {
        this.settings = settings
        mainOverlayView.applyStyle(settings.textSize, settings.opacityPercent)
        externalHost?.overlayView?.applyStyle(settings.textSize, settings.opacityPercent)
        update()
    }

    fun setGameRunning(isRunning: Boolean) {
        isGameRunning = isRunning
        update()
    }

    fun setResumed(isResumed: Boolean) {
        this.isResumed = isResumed
        update()
    }

    /** Menus and dialogs pause the game, so the overlay is hidden and stops sampling behind them. */
    fun setMenusOpen(areOpen: Boolean) {
        areMenusOpen = areOpen
        update()
    }

    fun setUsesBarAboveScreen(usesBar: Boolean) {
        usesBarAboveScreen = usesBar
        updatePlacement()
    }

    fun setSafeInsets(insets: Insets) {
        safeInsets = insets
        updatePlacement()
    }

    /** The external display's presentation, or null when there's none. */
    fun setPresentation(presentation: ExternalPresentation?) {
        externalHost?.let { host ->
            host.layoutView.removeOnLayoutChangeListener(placementListener)
            host.overlayView.removeOnLayoutChangeListener(placementListener)
        }
        externalHost = presentation?.let { Host(it.performanceOverlayView, it.layoutView, isMainDisplay = false) }
        externalHost?.let { host ->
            settings?.let { host.overlayView.applyStyle(it.textSize, it.opacityPercent) }
            host.layoutView.addOnLayoutChangeListener(placementListener)
            host.overlayView.addOnLayoutChangeListener(placementListener)
        }
        updatePlacement()
    }

    /** Moves the overlay to where the current layout and swap put its screen; layout changes call it on their own. */
    fun updatePlacement() {
        val text = overlayText
        val corner = settings?.corner
        val target = if (text != null && corner != null) findTarget() else null
        listOfNotNull(mainHost, externalHost).forEach { host ->
            if (host !== target?.first) {
                host.overlayView.isGone = true
            }
        }
        if (target == null || text == null || corner == null) {
            return
        }

        val (host, screenRect) = target
        val overlayView = host.overlayView
        if (overlayView.text !== text) {
            overlayView.text = text
        }
        overlayView.setFrameTimes(frameTimesMs)
        overlayView.isVisible = true
        val insets = if (host.isMainDisplay) safeInsets else Insets.NONE
        val bounds = Rect(
            insets.left,
            insets.top,
            host.layoutView.width - insets.left - insets.right,
            host.layoutView.height - insets.top - insets.bottom,
        )
        // The room depends on the layout only, not on the overlay's size, so the wrap it sets can't change the choice
        val barRoom = if (usesBarAboveScreen) {
            val obstacles = host.layoutView.getLayoutComponentViews().filter { !it.component.isScreen() && it.view.isVisible }.map { it.getRect() }
            PerformanceOverlayPlacement.findBarRoom(screenRect, corner, bounds, obstacles, barRoomMinWidthPx, barRoomMinHeightPx)
        } else {
            null
        }
        // A wrapped text is as wide as it may be, so the limit keeps it inside the bounds; set only on a change, as setting it asks for a layout
        val maxWidth = barRoom?.let { it.width - marginPx * 2 } ?: bounds.width
        if (overlayView.maxWidth != maxWidth) {
            overlayView.maxWidth = maxWidth
        }
        val position = if (barRoom != null) {
            PerformanceOverlayPlacement.placeInRoom(barRoom, corner, overlayView.width, marginPx)
        } else {
            PerformanceOverlayPlacement.place(screenRect, corner, overlayView.width, overlayView.height, marginPx, bounds)
        }
        overlayView.translationX = position.x.toFloat()
        overlayView.translationY = position.y.toFloat()
    }

    fun release() {
        sampler?.release()
        sampler = null
    }

    private fun update() {
        val shownSettings = settings?.takeIf { it.isEnabled && it.monitors.isNotEmpty() && isGameRunning && isResumed && !areMenusOpen }
        val config = shownSettings?.let {
            PerformanceOverlaySampler.Config(
                monitors = it.monitors,
                isFull = it.look == PerformanceOverlaySettings.Look.FULL,
                isStacked = it.layout == PerformanceOverlaySettings.Layout.STACKED,
            )
        }
        if (config != null && config != sampledConfig) {
            // Started, or restarted with the new monitors, look or layout
            val activeSampler = sampler ?: PerformanceOverlaySampler(context, gapPx, fpsProvider, ::onSample).also { sampler = it }
            activeSampler.start(config)
            sampledConfig = config
        } else if (config == null && sampledConfig != null) {
            sampler?.stop()
            sampledConfig = null
            // Values from before the pause aren't shown again when it resumes
            overlayText = null
            frameTimesMs = null
        }
        updatePlacement()
    }

    private fun onSample(text: CharSequence, frameTimesMs: FloatArray?) {
        // A graph alone, with every other monitor off, still shows
        overlayText = text.takeIf { it.isNotEmpty() || frameTimesMs != null }
        this.frameTimesMs = frameTimesMs
        updatePlacement()
    }

    /** The chosen screen on the main display, else on the external one, else the other screen, main display first. */
    private fun findTarget(): Pair<Host, Rect>? {
        val isTopScreen = settings?.screen != PerformanceOverlaySettings.Screen.BOTTOM
        val hosts = listOfNotNull(mainHost, externalHost)
        for (screen in listOf(isTopScreen, !isTopScreen)) {
            for (host in hosts) {
                host.layoutView.getDsScreenRect(screen)?.let { return host to it }
            }
        }
        return null
    }

    private fun dp(value: Float): Int {
        return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, context.resources.displayMetrics).roundToInt()
    }
}
