package me.magnum.melonds.ui.emulator.overlay

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.style.ForegroundColorSpan
import android.text.style.ReplacementSpan
import android.text.style.StyleSpan
import kotlin.math.roundToInt

/** Builds the performance overlay's text on a single line with [gapPx] between items, or stacked with one item a line and the values in one column. */
internal class PerformanceOverlayText(private val gapPx: Int) {

    companion object {
        const val FPS_COLOR = 0xFF6EE7A0.toInt()
        const val ITEM_GAP_DP = 12f
        private const val LABEL_COLOR = 0xFFBDBDBD.toInt()
        private const val VALUE_COLOR = 0xFFFFFFFF.toInt()
        private const val MEGABYTES_SHOWN_IN_GIGABYTES = 1000L
        // The longest label, VRAM or TEMP
        private const val STACKED_LABEL_WIDTH = 4
        // Joins the parts of one item, so a single line too wide for the display wraps only between items
        private const val NO_BREAK_SPACE = '\u00A0'

        /** Appends [kb] as whole MB with an M, or from 1000 MB as GB with one decimal and a G. */
        fun appendMemory(out: StringBuilder, kb: Long): StringBuilder {
            val mb = kb / 1024
            if (mb < MEGABYTES_SHOWN_IN_GIGABYTES) {
                return out.append(mb).append('M')
            }
            val tenthsOfGb = (kb * 10.0 / (1024 * 1024)).roundToInt()
            return out.append(tenthsOfGb / 10).append('.').append(tenthsOfGb % 10).append('G')
        }

        fun memory(kb: Long): String = appendMemory(StringBuilder(), kb).toString()

        /** Memory in use out of the total, e.g. 7.2G/11.1G. */
        fun memoryOfTotal(usedKb: Long, totalKb: Long): String {
            return appendMemory(appendMemory(StringBuilder(), usedKb).append('/'), totalKb).toString()
        }

        /** [mhz] as whole MHz, or from 1000 MHz as GHz with one decimal. */
        fun clock(mhz: Long): String {
            if (mhz < 1000) {
                return "${mhz}MHz"
            }
            val tenthsOfGhz = (mhz / 100.0).roundToInt()
            return "${tenthsOfGhz / 10}.${tenthsOfGhz % 10}GHz"
        }

        fun percent(percent: Int): String = "$percent%"

        fun temperature(celsius: Int): String = "$celsius°C"

        /** [label] with the spaces that put a stacked item's values in the value column. */
        fun stackedLabel(label: String): String = label.padEnd(STACKED_LABEL_WIDTH + 1)
    }

    private var text = SpannableStringBuilder()
    private var isStacked = false

    /** A new text of [values] each call, so an earlier one stays as it is; the Full look adds the clocks, a temperature per unit and the system's memory. */
    fun build(values: PerformanceOverlayValues, isFull: Boolean, isStacked: Boolean): CharSequence {
        text = SpannableStringBuilder()
        this.isStacked = isStacked
        values.fps?.let { addFps(it) }
        addItem("1%", values.onePercentLowFps?.toString())
        val cpuPercent = values.cpuPercent?.let { percent(it) }
        val gpuPercent = values.gpuPercent?.let { percent(it) }
        if (isFull) {
            addItem("CPU", cpuPercent, values.cpuClockMhz?.let { clock(it) }, values.cpuTemperatureC?.let { temperature(it) })
            addItem("GPU", gpuPercent, values.gpuClockMhz?.let { clock(it) }, values.gpuTemperatureC?.let { temperature(it) })
        } else {
            addItem("CPU", cpuPercent)
            addItem("GPU", gpuPercent)
        }
        addItem("RAM", values.ramKb?.let { memory(it) })
        if (isFull && values.systemUsedKb != null && values.systemTotalKb != null) {
            addItem("SYS", memoryOfTotal(values.systemUsedKb, values.systemTotalKb))
        }
        addItem("VRAM", values.gpuMemoryKb?.let { memory(it) })
        if (isFull) {
            addItem("BAT", values.batteryTemperatureC?.let { temperature(it) })
        } else {
            values.temperatureC?.let { addUnlabeledItem("TEMP", temperature(it)) }
        }
        return text
    }

    private fun addFps(fps: Int) {
        startItem()
        if (isStacked) {
            append(stackedLabel("FPS"), LABEL_COLOR)
            append(fps.toString(), FPS_COLOR, isBold = true)
        } else {
            append(fps.toString(), FPS_COLOR, isBold = true)
            append("${NO_BREAK_SPACE}FPS", LABEL_COLOR)
        }
    }

    /** Adds [label] and the [values] that aren't null with spaces between them, or nothing when all are null. */
    private fun addItem(label: String, vararg values: String?) {
        if (values.all { it == null }) {
            return
        }
        startItem()
        append(if (isStacked) stackedLabel(label) else "$label$NO_BREAK_SPACE", LABEL_COLOR)
        appendValues(values)
    }

    /** Adds a value that explains itself on a single line; it gets [stackedLabel] only when stacked, to stay in the value column. */
    private fun addUnlabeledItem(stackedLabel: String, value: String) {
        startItem()
        if (isStacked) {
            append(stackedLabel(stackedLabel), LABEL_COLOR)
        }
        append(value, VALUE_COLOR)
    }

    private fun appendValues(values: Array<out String?>) {
        var isFirst = true
        for (value in values) {
            if (value == null) continue
            append(if (isFirst) value else "$NO_BREAK_SPACE$value", VALUE_COLOR)
            isFirst = false
        }
    }

    private fun startItem() {
        if (text.isEmpty()) {
            return
        }
        if (isStacked) {
            text.append('\n')
        } else {
            // A space that takes the gap's width, so the line still reads as words to accessibility services
            val start = text.length
            text.append(' ')
            text.setSpan(GapSpan(gapPx), start, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
    }

    private fun append(value: String, color: Int, isBold: Boolean = false) {
        val start = text.length
        text.append(value)
        text.setSpan(ForegroundColorSpan(color), start, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        if (isBold) {
            text.setSpan(StyleSpan(Typeface.BOLD), start, text.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
    }

    private class GapSpan(private val widthPx: Int) : ReplacementSpan() {
        override fun getSize(paint: Paint, text: CharSequence?, start: Int, end: Int, fm: Paint.FontMetricsInt?): Int {
            // Keeps the line as tall as the text around it
            fm?.let { paint.getFontMetricsInt(it) }
            return widthPx
        }

        override fun draw(canvas: Canvas, text: CharSequence?, start: Int, end: Int, x: Float, top: Int, y: Int, bottom: Int, paint: Paint) {
            // Empty space
        }
    }
}
