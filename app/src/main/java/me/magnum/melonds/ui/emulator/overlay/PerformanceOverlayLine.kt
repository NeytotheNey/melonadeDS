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

/** Builds one line of the performance overlay: green bold FPS, grey labels, white values, [gapPx] between items. */
internal class PerformanceOverlayLine(private val gapPx: Int) {

    companion object {
        private const val FPS_COLOR = 0xFF6EE7A0.toInt()
        private const val LABEL_COLOR = 0xFFBDBDBD.toInt()
        private const val VALUE_COLOR = 0xFFFFFFFF.toInt()
        private const val MEGABYTES_SHOWN_IN_GIGABYTES = 1000L

        /** Appends [kb] as whole MB with an M, or from 1000 MB as GB with one decimal and a G. */
        fun appendMemory(out: StringBuilder, kb: Long): StringBuilder {
            val mb = kb / 1024
            if (mb < MEGABYTES_SHOWN_IN_GIGABYTES) {
                return out.append(mb).append('M')
            }
            val tenthsOfGb = (kb * 10.0 / (1024 * 1024)).roundToInt()
            return out.append(tenthsOfGb / 10).append('.').append(tenthsOfGb % 10).append('G')
        }
    }

    private var text = SpannableStringBuilder()
    private val scratch = StringBuilder()

    /** Starts a new line, leaving the one [build] returned as it is. */
    fun clear() {
        text = SpannableStringBuilder()
    }

    fun addFps(fps: Int) {
        startItem()
        append(fps.toString(), FPS_COLOR, isBold = true)
        append(" FPS", LABEL_COLOR)
    }

    fun addOnePercentLow(fps: Int) {
        addLabeled("1%", fps.toString())
    }

    fun addPercent(label: String, percent: Int) {
        scratch.setLength(0)
        addLabeled(label, scratch.append(percent).append('%').toString())
    }

    fun addMemory(label: String, kb: Long) {
        scratch.setLength(0)
        addLabeled(label, appendMemory(scratch, kb).toString())
    }

    fun addTemperature(celsius: Int) {
        startItem()
        scratch.setLength(0)
        append(scratch.append(celsius).append("°C").toString(), VALUE_COLOR)
    }

    fun build(): CharSequence = text

    private fun addLabeled(label: String, value: String) {
        startItem()
        append(label, LABEL_COLOR)
        append(" ", VALUE_COLOR)
        append(value, VALUE_COLOR)
    }

    private fun startItem() {
        if (text.isNotEmpty()) {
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
