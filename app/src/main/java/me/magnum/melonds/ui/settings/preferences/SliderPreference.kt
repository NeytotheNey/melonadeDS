package me.magnum.melonds.ui.settings.preferences

import android.content.Context
import android.util.AttributeSet
import android.view.KeyEvent
import android.view.View
import android.widget.TextView
import androidx.core.content.withStyledAttributes
import androidx.preference.PreferenceViewHolder
import androidx.preference.SeekBarPreference
import me.magnum.melonds.R
import me.magnum.melonds.ui.settings.rows.RowRange
import me.magnum.melonds.ui.settings.rows.TerminalRowLayout
import me.magnum.melonds.ui.settings.rows.TerminalSliderView
import me.magnum.melonds.ui.settings.rows.sliderValueAt

/** SeekBarPreference drawn as a bar of cells; every change goes through [setValue] so both always show the stored value. */
class SliderPreference(context: Context, attrs: AttributeSet?) : SeekBarPreference(context, attrs) {

    private var isTrackingTouch = false
    // Only an app:seekBarIncrement set in the XML steps the slider; SeekBarPreference fills in its own increment otherwise
    private var sliderStep = 1

    init {
        layoutResource = R.layout.preference_slider
        context.withStyledAttributes(attrs, intArrayOf(androidx.preference.R.attr.seekBarIncrement)) {
            sliderStep = getInt(0, 1)
        }
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)

        val slider = holder.findViewById(R.id.slider) as TerminalSliderView
        val summaryView = holder.findViewById(android.R.id.summary) as TextView?

        // SeekBarPreference saves D-pad changes on its hidden SeekBar without notifying, so the keys are handled here
        holder.itemView.setOnKeyListener { view, keyCode, event -> onRowKey(view, keyCode, event) }

        val sliderMax = if (max > min) max else min + 1
        // The slider moves in whole steps over the range
        val step = sliderStep.takeIf { it > 1 && (sliderMax - min) % it == 0 } ?: 1
        slider.setRange(min, sliderMax, step)
        val shownValue = value.coerceIn(min, sliderMax)
        slider.value = min + (shownValue - min + step / 2) / step * step

        if (summary.isNullOrEmpty()) {
            summaryView?.text = value.toString()
            summaryView?.visibility = View.VISIBLE
        }

        (holder.itemView as TerminalRowLayout).range = if (isAdjustable) rowRange(sliderMax, step, summaryView?.text) else null

        // Set again on each bind, since the view can be bound again while the player drags the slider
        slider.onValueChange = { newValue ->
            if (summary.isNullOrEmpty()) {
                summaryView?.text = newValue.toString()
            }
            if (updatesContinuously || !isTrackingTouch) {
                commitValue(newValue)
            }
        }
        slider.onTrackingChange = { tracking ->
            isTrackingTouch = tracking
            if (!tracking) {
                if (slider.value != value) {
                    commitValue(slider.value)
                }
                // Move the slider back if the change listener rejected the new value
                if (slider.value != value) {
                    slider.value = value
                }
            }
        }
    }

    // A screen reader's actions go the same way as the keys and the bar
    private fun rowRange(sliderMax: Int, step: Int, text: CharSequence?) = RowRange(
        min = min,
        max = sliderMax,
        value = value,
        text = text,
        onStep = ::stepValue,
        onSet = { commitValue(sliderValueAt((it - min) / (sliderMax - min), min, sliderMax, step)) },
    )

    private fun stepValue(isUp: Boolean) {
        val step = seekBarIncrement.coerceAtLeast(1)
        commitValue((if (isUp) value + step else value - step).coerceIn(min, max))
    }

    private fun onRowKey(view: View, keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode != KeyEvent.KEYCODE_DPAD_LEFT && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) {
            return false
        }
        if (!isAdjustable || !isEnabled) {
            return false
        }
        if (event.action != KeyEvent.ACTION_DOWN) {
            // Consume the key up too, so it doesn't move the focus
            return true
        }

        val isRtl = view.layoutDirection == View.LAYOUT_DIRECTION_RTL
        stepValue(isUp = (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) != isRtl)
        return true
    }

    private fun commitValue(newValue: Int) {
        if (newValue != value && callChangeListener(newValue)) {
            value = newValue
        }
    }
}
