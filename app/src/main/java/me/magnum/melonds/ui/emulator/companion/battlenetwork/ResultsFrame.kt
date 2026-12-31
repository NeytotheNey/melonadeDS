package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import me.magnum.melonds.ui.emulator.companion.CompanionArea
import me.magnum.melonds.ui.emulator.companion.CompanionTheme

/** Draws the panels of the second game's results menu, a pixel of [canvas] for each of the game's; only their straight parts are longer there. */
internal class ResultsFrame(private val canvas: Canvas, private val theme: CompanionTheme) {
    private val paint = Paint()

    /** A panel with [barHeight] lines of plain color in its top bar. */
    fun drawPanel(area: CompanionArea, barHeight: Int) {
        val barBottom = area.top + 1 + barHeight
        fill(theme.panel, area.left + 4, barBottom, area.right - 4, area.bottom - 2)
        for (y in barBottom until area.bottom - FOOT_HEIGHT) {
            val line = (y - barBottom) % LEFT_SIDE.size
            LEFT_SIDE[line].forEachIndexed { x, letter -> fill(getSideColor(letter), area.left + x, y, area.left + x + 1, y + 1) }
            RIGHT_SIDE[line].forEachIndexed { x, letter -> fill(getSideColor(letter), area.right - 1 - x, y, area.right - x, y + 1) }
        }
        drawBar(area, barBottom)
        drawShoulders(area, barBottom)
        drawFoot(area)
    }

    fun drawStud(left: Int, top: Int) {
        fill(LIGHT, left, top, left + 3, top + 3)
        fill(theme.dark, left, top, left + 2, top + 2)
    }

    // The bar between the shoulders, darker to its ends along a slant
    private fun drawBar(area: CompanionArea, bottom: Int) {
        fill(LIT_FRAME, area.left + 3, area.top, area.right - 3, area.top + 1)
        fill(theme.frame, area.left + 3, area.top + 1, area.right - 3, bottom)
        for (y in area.top + 1 until bottom) {
            val dark = 16 - (y - area.top - 1) / 2
            fillBoth(area, DARK_FRAME, 3, y, dark, y + 1)
            fillBoth(area, LIT_FRAME, dark, y, dark + 4, y + 1)
        }
    }

    private fun drawShoulders(area: CompanionArea, barBottom: Int) {
        val top = area.top + 5
        fill(theme.frame, area.left, top - 1, area.left + 3, top)
        fill(LIT_FRAME, area.right - 3, top - 1, area.right, top)
        fill(theme.frame, area.left, top, area.left + 1, barBottom + 3)
        fill(theme.frameEdge, area.right - 1, top, area.right, barBottom + 3)
        fillBoth(area, DARK_FRAME, 1, top, 6, barBottom + 2)
        fill(theme.frameEdge, area.left + 6, barBottom, area.right - 6, barBottom + 2)
        fill(PANEL_SHADOW, area.left + 5, barBottom + 2, area.right - 5, barBottom + 4)
        fill(theme.frame, area.right - 6, barBottom, area.right - 5, barBottom + 3)
    }

    private fun drawFoot(area: CompanionArea) {
        val top = area.bottom - 7
        fillBoth(area, DARK_FRAME, 1, top, 7, top + 4)
        fillBoth(area, LIT_FRAME, 4, top, 7, top + 1)
        fill(theme.frame, area.left, top, area.left + 1, top + 3)
        fill(theme.frameEdge, area.right - 1, top, area.right, top + 3)
        fill(theme.frame, area.right - 7, top, area.right - 6, top + 3)
        fillBoth(area, theme.frameEdge, 0, top + 3, 3, top + 4)
        fill(theme.frame, area.left + 3, top + 4, area.right - 3, top + 6)
        fillBoth(area, DARK_FRAME, 3, top + 4, 8, top + 6)
        fillBoth(area, LIT_FRAME, 8, top + 4, 12, top + 6)
        fill(theme.frameEdge, area.left + 3, top + 6, area.right - 3, top + 7)
    }

    /** From [start] to [end] from the area's left edge, and the same from its right one. */
    private fun fillBoth(area: CompanionArea, color: Int, start: Int, top: Int, end: Int, bottom: Int) {
        fill(color, area.left + start, top, area.left + end, bottom)
        fill(color, area.right - end, top, area.right - start, bottom)
    }

    private fun fill(color: Int, left: Int, top: Int, right: Int, bottom: Int) {
        paint.color = color
        canvas.drawRect(left.toFloat(), top.toFloat(), right.toFloat(), bottom.toFloat(), paint)
    }

    private fun getSideColor(letter: Char) = when (letter) {
        'f' -> theme.frame
        'd' -> DARK_FRAME
        'e' -> theme.frameEdge
        else -> PANEL_SHADOW
    }

    companion object {
        /** The lower right edge of what is let into the panel. */
        val LIGHT = Color.rgb(148, 165, 156)
        private val LIT_FRAME = Color.rgb(247, 123, 16)
        private val DARK_FRAME = Color.rgb(247, 107, 0)
        private val PANEL_SHADOW = Color.rgb(74, 90, 99)

        private const val FOOT_HEIGHT = 6

        // The waves of the sides from the outside in, which repeat every eight lines: frame, dark frame, edge and shadow
        private val LEFT_SIDE = listOf("fdddes", "fdddes", "fdddes", "fdddes", "fddees", "fddess", "fddes", "fddes")
        private val RIGHT_SIDE = listOf("edddf", "edddf", "edddf", "edddf", "eddf", "eddf", "eddf", "eddf")
    }
}
