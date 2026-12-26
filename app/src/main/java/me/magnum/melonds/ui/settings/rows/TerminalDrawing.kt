package me.magnum.melonds.ui.settings.rows

import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Path
import android.util.TypedValue
import android.view.View
import android.widget.TextView
import androidx.annotation.ColorInt
import androidx.compose.ui.graphics.toArgb
import androidx.core.content.res.ResourcesCompat
import androidx.core.graphics.drawable.toDrawable
import androidx.core.widget.TextViewCompat
import me.magnum.melonds.ui.common.terminal.TERMINAL_BIG_FONT
import me.magnum.melonds.ui.common.terminal.TERMINAL_MONO_FEATURES
import me.magnum.melonds.ui.common.terminal.TERMINAL_MONO_FONT
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.cellRow
import me.magnum.melonds.ui.common.terminal.cutCornerPoints
import me.magnum.melonds.ui.common.terminal.terminalBigFontPx
import me.magnum.melonds.ui.common.terminal.terminalFontPixel
import me.magnum.melonds.ui.common.terminal.terminalLinePx
import me.magnum.melonds.ui.common.terminal.terminalMonoFontPx
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.roundToInt

/** The height of the boxes in a row's control, in dp. */
internal const val CONTROL_HEIGHT_DP = 44f
internal const val LABEL_SPACING_EM = 0.06f

private const val DASH_DP = 3f
private const val SCROLL_BAR_DP = 2f
private const val ON_FILL_CELL_ALPHA = 0.2f
// Font pixels from line to line, as in the kit's wrapped titles
private const val BIG_LINE_FONT_PIXELS = 17

/** The colors a row gives its parts; [active] is while it has the focus or is pressed. */
class RowInk(colors: TerminalColors, active: Boolean) {
    // Only the light theme fills the row with the accent, where the pale line and dim text would vanish
    private val onFill = active && !colors.dark

    @ColorInt val title = (if (active) colors.rowTitle else colors.ink).toArgb()
    @ColorInt val detail = (if (active) colors.rowDetail else colors.dim).toArgb()
    @ColorInt val value = colors.ink.toArgb()
    @ColorInt val box = (if (onFill) colors.ink else colors.line).toArgb()
    @ColorInt val boxText = (if (onFill) colors.ink else colors.dim).toArgb()
    @ColorInt val selected = colors.selected.toArgb()
    @ColorInt val onSelected = colors.onSelected.toArgb()
    @ColorInt val pressed = colors.pressed.toArgb()
    @ColorInt val cellOff = (if (onFill) colors.ink.copy(alpha = ON_FILL_CELL_ALPHA) else colors.cellOff).toArgb()
}

/** A part of a row that draws itself in the colors the row gives it. */
interface RowPart {
    fun applyInk(ink: RowInk)
}

internal fun View.dpPx(dp: Float): Int = (dp * resources.displayMetrics.density).roundToInt()

internal val View.linePx: Float get() = terminalLinePx(1f, resources.displayMetrics.density)

internal val View.isRtl: Boolean get() = layoutDirection == View.LAYOUT_DIRECTION_RTL

/** Jersey 10 near [sizeDp], with whole font pixels. */
internal fun TextView.useBigFont(sizeDp: Float) {
    val fontPixel = terminalFontPixel(sizeDp, resources.displayMetrics.density)
    typeface = ResourcesCompat.getFont(context, TERMINAL_BIG_FONT)
    letterSpacing = 0f
    setTextSize(TypedValue.COMPLEX_UNIT_PX, terminalBigFontPx(fontPixel))
    TextViewCompat.setLineHeight(this, BIG_LINE_FONT_PIXELS * fontPixel)
}

/** JetBrains Mono at [sizeDp], which follows the font scale as in the kit. */
internal fun TextView.useMonoFont(sizeDp: Float, spacingEm: Float = 0f) {
    typeface = ResourcesCompat.getFont(context, TERMINAL_MONO_FONT)
    fontFeatureSettings = TERMINAL_MONO_FEATURES
    letterSpacing = spacingEm
    // A row's title can change from the big font's tight lines
    setLineSpacing(0f, 1f)
    setTextSize(TypedValue.COMPLEX_UNIT_PX, terminalMonoFontPx(sizeDp, resources.displayMetrics.density, resources.configuration.fontScale))
}

/** Mono text at [sizeDp] whose longest word fits [width] pixels: without the letter spacing if needed, then smaller. */
internal fun TextView.useMonoFontForWords(width: Int, sizeDp: Float, spacingEm: Float) {
    useMonoFont(sizeDp, spacingEm)
    if (longestWord() <= width) return
    letterSpacing = 0f
    if (longestWord() <= width) return
    val size = fittingTextSize(textSize, width) {
        setTextSize(TypedValue.COMPLEX_UNIT_PX, it)
        longestWord()
    }
    setTextSize(TypedValue.COMPLEX_UNIT_PX, size)
}

/** The largest whole text size up to [size] whose [widthAt] fits [width], at least 1; letters round to whole pixels, so each size is measured. */
internal fun fittingTextSize(size: Float, width: Int, widthAt: (Float) -> Float): Float {
    var fitting = floor(size)
    while (fitting > 1f && widthAt(fitting) > width) fitting--
    return fitting.coerceAtLeast(1f)
}

private fun TextView.longestWord(): Float = ceil(text.split(' ').maxOf { paint.measureText(it) })

/** A thin scroll bar in the line color, which stays quiet beside the rows. */
internal fun View.useThinScrollBar(colors: TerminalColors) {
    scrollBarSize = dpPx(SCROLL_BAR_DP)
    verticalScrollbarThumbDrawable = colors.line.toArgb().toDrawable()
}

/** Sets this path to a box with its top end and bottom start corners cut by [cut], moved in by [inset]. */
internal fun Path.setCutBox(width: Float, height: Float, cut: Float, inset: Float, isRtl: Boolean) {
    reset()
    cutCornerPoints(width, height, cut, cut, inset).forEachIndexed { index, point ->
        val x = if (isRtl) width - point.x else point.x
        if (index == 0) moveTo(x, point.y) else lineTo(x, point.y)
    }
    close()
}

/** Draws a frame [width] pixels thick inside the box's edges, [inset] in from them. */
internal fun Canvas.drawFrame(boxWidth: Int, boxHeight: Int, width: Float, inset: Float, paint: Paint) {
    val edge = inset + width / 2
    paint.style = Paint.Style.STROKE
    paint.strokeWidth = width
    drawRect(edge, edge, boxWidth - edge, boxHeight - edge, paint)
    paint.style = Paint.Style.FILL
}

/** A paint for the dashed line of [view]'s display. */
internal fun dashedLinePaint(view: View): Paint {
    val dash = terminalLinePx(DASH_DP, view.resources.displayMetrics.density)
    return Paint().apply {
        style = Paint.Style.STROKE
        strokeWidth = view.linePx
        pathEffect = DashPathEffect(floatArrayOf(dash, dash), 0f)
    }
}

/** Draws [cells] whole cells across [width] from [left], the first [lit] of them, from the start side, with [on]. */
internal fun Canvas.drawCells(left: Int, top: Int, width: Int, height: Int, lit: Int, cells: Int, gap: Int, isRtl: Boolean, paint: Paint, @ColorInt on: Int, @ColorInt off: Int) {
    val row = cellRow(width, cells, gap)
    for (cell in 0 until cells) {
        val start = row.start(cell)
        val x = left + if (isRtl) width - start - row.cellWidth else start
        paint.color = if (cell < lit) on else off
        drawRect(x.toFloat(), top.toFloat(), (x + row.cellWidth).toFloat(), (top + height).toFloat(), paint)
    }
}
