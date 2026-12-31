package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import me.magnum.melonds.ui.emulator.companion.CompanionArea
import me.magnum.melonds.ui.emulator.companion.CompanionTheme
import kotlin.math.min

/** The pieces of the second game's results menu that come from the player's ROM, each null if it isn't there; sizes in the menu's pixels, as in BattleNetworkMenuArt. */
internal class ResultsArt(val emblem: Bitmap?, val leftSide: Bitmap?, val rightSide: Bitmap?) {
    companion object {
        const val EMBLEM_WIDTH = 32
        const val EMBLEM_HEIGHT = 25
        const val LEFT_SIDE_WIDTH = 6
        const val RIGHT_SIDE_WIDTH = 5
        const val SIDE_HEIGHT = 8
    }
}

/** Draws the panels of the second game's results menu, a pixel of [canvas] for each of the game's; only their straight parts are longer there. */
internal class ResultsFrame(private val canvas: Canvas, private val theme: CompanionTheme, private val art: ResultsArt) {
    private val paint = Paint()

    /** A panel with [barHeight] lines of plain color in its top bar. */
    fun drawPanel(area: CompanionArea, barHeight: Int) {
        val barBottom = area.top + 1 + barHeight
        fill(theme.panel, area.left + 4, barBottom, area.right - 4, area.bottom - 2)
        drawSides(area, barBottom, area.bottom - FOOT_HEIGHT)
        drawBar(area, barBottom)
        drawShoulders(area, barBottom)
        drawFoot(area)
    }

    fun drawStud(left: Int, top: Int) {
        fill(LIGHT, left, top, left + 3, top + 3)
        fill(theme.dark, left, top, left + 2, top + 2)
    }

    fun drawEmblem(left: Int, top: Int) {
        art.emblem?.let { drawPiece(it, left, top, ResultsArt.EMBLEM_WIDTH, ResultsArt.EMBLEM_HEIGHT) }
    }

    private fun drawSides(area: CompanionArea, top: Int, bottom: Int) {
        // Straight ones, which the ROM's cover
        fillBoth(area, DARK_FRAME, 1, top, 4, bottom)
        fill(theme.frame, area.left, top, area.left + 1, bottom)
        fill(theme.frameEdge, area.left + 4, top, area.left + 5, bottom)
        fill(theme.frame, area.right - 5, top, area.right - 4, bottom)
        fill(theme.frameEdge, area.right - 1, top, area.right, bottom)
        for (y in top until bottom step ResultsArt.SIDE_HEIGHT) {
            val height = min(ResultsArt.SIDE_HEIGHT, bottom - y)
            art.leftSide?.let { drawPiece(it, area.left, y, ResultsArt.LEFT_SIDE_WIDTH, height) }
            art.rightSide?.let { drawPiece(it, area.right - ResultsArt.RIGHT_SIDE_WIDTH, y, ResultsArt.RIGHT_SIDE_WIDTH, height) }
        }
    }

    /** The first [height] lines of [piece]; with a target, as the canvas scales a bitmap of another density without one. */
    private fun drawPiece(piece: Bitmap, left: Int, top: Int, width: Int, height: Int) {
        canvas.drawBitmap(piece, Rect(0, 0, width, height), Rect(left, top, left + width, top + height), null)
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

    companion object {
        /** The lower right edge of what is let into the panel. */
        val LIGHT = Color.rgb(148, 165, 156)
        private val LIT_FRAME = Color.rgb(247, 123, 16)
        private val DARK_FRAME = Color.rgb(247, 107, 0)
        private val PANEL_SHADOW = Color.rgb(74, 90, 99)

        private const val FOOT_HEIGHT = 6
    }
}
