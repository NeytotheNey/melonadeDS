package me.magnum.melonds.ui.emulator.pause

import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp

private val SIDE_BY_SIDE_MIN_WIDTH = 600.dp

// The space the two layouts were drawn for
private val LANDSCAPE_WIDTH = 1280.dp
private val LANDSCAPE_HEIGHT = 720.dp
private val PORTRAIT_WIDTH = 412.dp
private val PORTRAIT_HEIGHT = 915.dp

private const val MIN_SCALE = 0.5f

// How much more than the width the big pieces may grow, for a tall screen like the Duo's lower one
private const val TALL_GROWTH = 1.35f

/** Sizes and places of the pause menu's parts, measured from the edges of the space that is safe to draw in. */
internal class PauseMenuLayout(
    /** The frame beside the menu instead of on top of it. */
    val sideBySide: Boolean,
    /** The frame's width beside the menu, or its height on top of it. */
    val frameExtent: Dp,
    val titleStart: Dp,
    val titleTop: Dp,
    val titleSize: Dp,
    val titleOffset: Dp,
    val bodyStart: Dp,
    val bodyTop: Dp,
    val bodyEnd: Dp,
    /** How far Resume reaches over the frame. */
    val resumeOverlap: Dp,
    val resumeHeight: Dp,
    val resumeSize: Dp,
    val resumeCut: Dp,
    val rowHeight: Dp,
)

/** The layout for the space the menu gets: the frame beside it in a wide one, on top of it in any other. */
internal fun pauseMenuLayout(width: Dp, height: Dp): PauseMenuLayout {
    return if (width >= SIDE_BY_SIDE_MIN_WIDTH && width >= height) landscapeLayout(width, height) else portraitLayout(width, height)
}

private fun landscapeLayout(width: Dp, height: Dp): PauseMenuLayout {
    val across = (width / LANDSCAPE_WIDTH).coerceIn(MIN_SCALE, 1.5f)
    val scale = minOf(across * TALL_GROWTH, height / LANDSCAPE_HEIGHT).coerceIn(MIN_SCALE, 1.5f)
    return PauseMenuLayout(
        sideBySide = true,
        frameExtent = 480.dp * across,
        titleStart = 392.dp * across,
        titleTop = 34.dp * scale,
        titleSize = 168.dp * scale,
        titleOffset = 12.dp * scale,
        bodyStart = 530.dp * across,
        bodyTop = 150.dp * scale,
        bodyEnd = 20.dp,
        resumeOverlap = 110.dp * across,
        resumeHeight = 142.dp * scale,
        resumeSize = 132.dp * scale,
        resumeCut = 40.dp * scale,
        rowHeight = (88.dp * scale).coerceIn(64.dp, 96.dp),
    )
}

private fun portraitLayout(width: Dp, height: Dp): PauseMenuLayout {
    val scale = minOf(width / PORTRAIT_WIDTH, height / PORTRAIT_HEIGHT).coerceIn(MIN_SCALE, 1.5f)
    return PauseMenuLayout(
        sideBySide = false,
        frameExtent = 236.dp * scale,
        titleStart = 7.dp,
        titleTop = 189.dp * scale,
        titleSize = 134.dp * scale,
        titleOffset = 9.dp * scale,
        bodyStart = 12.dp,
        bodyTop = 296.dp * scale,
        bodyEnd = 12.dp,
        resumeOverlap = 0.dp,
        resumeHeight = 128.dp * scale,
        resumeSize = 108.dp * scale,
        resumeCut = 40.dp * scale,
        rowHeight = (96.dp * scale).coerceIn(64.dp, 96.dp),
    )
}

private val MIN_SLOT_HEIGHT = 110.dp

// A slot card's name line and paddings under its 4:3 picture
private val SLOT_LABEL_HEIGHT = 40.dp
internal val SLOT_GAP = 8.dp

/** The height of a slot card so that [rows] of them fill [room], but no taller than its picture needs and not too low to see it. */
internal fun slotCardHeight(cardWidth: Dp, rows: Int, room: Dp): Dp {
    val natural = cardWidth * 3 / 4 + SLOT_LABEL_HEIGHT
    val fitting = (room - SLOT_GAP * (rows - 1)) / rows
    return minOf(natural, maxOf(fitting, MIN_SLOT_HEIGHT))
}

/** How many buttons go in each row of the Game tab: two, or three in the first of two rows when five have the [wide] room for it. */
internal fun actionRows(count: Int, wide: Boolean): List<Int> {
    if (wide && count == 5) return listOf(3, 2)
    return List(count / 2) { 2 } + List(count % 2) { 1 }
}
