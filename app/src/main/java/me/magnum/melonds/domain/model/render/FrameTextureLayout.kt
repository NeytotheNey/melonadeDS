package me.magnum.melonds.domain.model.render

import me.magnum.melonds.domain.model.SCREEN_GAP
import me.magnum.melonds.domain.model.SCREEN_HEIGHT

/** Where the screens' rows are in a frame texture as v coordinates; without a margin it is the old layout. */
data class FrameTextureLayout(val topScreenMargin: Int, val oneScreenHeight: Int = 0) {

    // A one-screen frame's only screen is its top screen and fills the texture
    val isOneScreen get() = oneScreenHeight > 0

    val topScreenRows = (if (isOneScreen) oneScreenHeight else SCREEN_HEIGHT) + 2 * topScreenMargin.coerceAtLeast(0)
    val frameRows = (if (isOneScreen) topScreenRows else topScreenRows + SCREEN_GAP + SCREEN_HEIGHT).toFloat()
    private val bottomScreenStartRow = topScreenRows + SCREEN_GAP

    // The gap's 2 rows are one on each side of the split, which is the middle (0.5) without a margin
    private val lineRelativeSize = 1f / frameRows
    private val split = (topScreenRows + SCREEN_GAP / 2) / frameRows

    // The end of the top screen's half and the start of the bottom screen's
    val topScreenBottomV = if (isOneScreen) 1f else split - lineRelativeSize
    val bottomScreenTopV = if (isOneScreen) 1f else split + lineRelativeSize

    /** The v of [row] of the top screen's half; its edges are exactly 0 and [topScreenBottomV]. */
    fun topScreenV(row: Float): Float = when {
        row <= 0f -> 0f
        row >= topScreenRows -> topScreenBottomV
        else -> row / frameRows
    }

    /** The v of [row] of the bottom screen's half; its edges are exactly [bottomScreenTopV] and 1. */
    fun bottomScreenV(row: Float): Float = when {
        row <= 0f -> bottomScreenTopV
        row >= SCREEN_HEIGHT -> 1f
        else -> (bottomScreenStartRow + row) / frameRows
    }

    companion object {
        // The Lua overlay texture always has the margin-free layout (LuaOverlay::kHeight)
        val OVERLAY = FrameTextureLayout(0)
    }
}
