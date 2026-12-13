package me.magnum.melonds.ui.settings.preferences

import android.annotation.SuppressLint
import android.content.Context
import android.util.AttributeSet
import android.util.TypedValue
import android.view.Gravity
import android.widget.FrameLayout
import androidx.core.view.isVisible
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.PerformanceMonitor
import me.magnum.melonds.domain.model.PerformanceOverlaySettings
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlaySampler
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayText
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayValues
import me.magnum.melonds.ui.emulator.overlay.PerformanceOverlayView
import kotlin.math.roundToInt

/** Shows the performance overlay as the settings given to [show] make it, with example values, over a stand-in game picture. */
class PerformanceOverlayPreviewPreference(context: Context, attrs: AttributeSet?) : Preference(context, attrs) {

    private var settings: PerformanceOverlaySettings? = null
    private var unavailableMonitors: Set<PerformanceMonitor> = emptySet()
    private val text = PerformanceOverlayText(
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, PerformanceOverlayText.ITEM_GAP_DP, context.resources.displayMetrics).roundToInt(),
    )
    // Steady frames with a few slow ones, so the graph has something to show
    private val exampleFrameTimesMs = FloatArray(PerformanceOverlaySampler.GRAPH_FRAMES) { i ->
        when {
            i == 150 -> 33f
            i % 53 == 52 -> 22f
            else -> 16.7f
        }
    }

    init {
        layoutResource = R.layout.preference_perf_overlay_preview
        isSelectable = false
    }

    /** Draws the preview again for [settings], leaving out the monitors this device can't read. */
    fun show(settings: PerformanceOverlaySettings, unavailableMonitors: Set<PerformanceMonitor>) {
        this.settings = settings
        this.unavailableMonitors = unavailableMonitors
        notifyChanged()
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        val overlayView = holder.findViewById(R.id.perf_overlay_preview_overlay) as PerformanceOverlayView
        val currentSettings = settings
        if (currentSettings == null || !currentSettings.isEnabled) {
            overlayView.isVisible = false
            return
        }

        val isFull = currentSettings.look == PerformanceOverlaySettings.Look.FULL
        val isStacked = currentSettings.layout == PerformanceOverlaySettings.Layout.STACKED
        val isGraphShown = isFull && isStacked && PerformanceMonitor.FRAME_TIME_GRAPH in currentSettings.monitors
        val overlayText = text.build(exampleValues(currentSettings.monitors), isFull, isStacked)
        overlayView.applyStyle(currentSettings.textSize, currentSettings.opacityPercent)
        overlayView.text = overlayText
        overlayView.setFrameTimes(exampleFrameTimesMs.takeIf { isGraphShown })
        overlayView.isVisible = overlayText.isNotEmpty() || isGraphShown

        // Left and right, not start and end: the overlay's corners are the game picture's, whatever the text direction
        @SuppressLint("RtlHardcoded")
        val gravity = (if (currentSettings.corner.isLeft) Gravity.LEFT else Gravity.RIGHT) or (if (currentSettings.corner.isTop) Gravity.TOP else Gravity.BOTTOM)
        val layoutParams = overlayView.layoutParams as FrameLayout.LayoutParams
        if (layoutParams.gravity != gravity) {
            layoutParams.gravity = gravity
            overlayView.layoutParams = layoutParams
        }
    }

    /** Example values for the [checked] monitors; like the overlay, a unit's clock and the system's memory show even where its own value can't be read. */
    private fun exampleValues(checked: Set<PerformanceMonitor>): PerformanceOverlayValues {
        val readable = checked - unavailableMonitors
        val isTemperatureShown = PerformanceMonitor.TEMPERATURE in readable
        return PerformanceOverlayValues(
            fps = 60.takeIf { PerformanceMonitor.FPS in readable },
            onePercentLowFps = 54.takeIf { PerformanceMonitor.ONE_PERCENT_LOW in readable },
            cpuPercent = 34.takeIf { PerformanceMonitor.CPU in readable },
            cpuClockMhz = 3200L.takeIf { PerformanceMonitor.CPU in checked },
            cpuTemperatureC = 61.takeIf { isTemperatureShown },
            gpuPercent = 61.takeIf { PerformanceMonitor.GPU in readable },
            gpuClockMhz = 680L.takeIf { PerformanceMonitor.GPU in checked },
            gpuTemperatureC = 58.takeIf { isTemperatureShown },
            ramKb = (412L * 1024).takeIf { PerformanceMonitor.RAM in readable },
            systemUsedKb = (7372L * 1024).takeIf { PerformanceMonitor.RAM in checked },
            systemTotalKb = (11366L * 1024).takeIf { PerformanceMonitor.RAM in checked },
            gpuMemoryKb = (96L * 1024).takeIf { PerformanceMonitor.GPU_MEMORY in readable },
            batteryTemperatureC = 36.takeIf { isTemperatureShown },
            temperatureC = 61.takeIf { isTemperatureShown },
        )
    }
}
