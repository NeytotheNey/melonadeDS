package me.magnum.melonds.ui.emulator.gbamascot

import kotlin.math.min
import kotlin.math.roundToInt

/** A rectangle in view pixels. */
internal data class GbaCompanionArea(val left: Int, val top: Int, val right: Int, val bottom: Int) {
    val width get() = right - left
    val height get() = bottom - top
    val centerX get() = (left + right) / 2f
    val centerY get() = (top + bottom) / 2f

    fun inset(by: Int) = GbaCompanionArea(left + by, top + by, right - by, bottom - by)
}

/** Where the companion's parts are in a view of this size, on a grid of at least 320x240 units that fills it. */
internal class GbaCompanionLayout(width: Int, height: Int) {
    val unit = min(width.coerceAtLeast(1) / GRID_WIDTH, height.coerceAtLeast(1) / GRID_HEIGHT)
    private val gridWidth = width / unit
    private val gridHeight = height / unit

    /** Device pixels for each pixel of the font. */
    val fontPixel = (unit * FONT_PIXEL).roundToInt().coerceAtLeast(1)

    val mainPanel = area(PANEL_INSET, PANEL_INSET, gridWidth - PANEL_INSET, gridHeight - MAIN_PANEL_BOTTOM)
    val statsPanel = area(PANEL_INSET, gridHeight - STATS_PANEL_TOP, gridWidth - PANEL_INSET, gridHeight - PANEL_INSET)
    val map = area(MAP_INSET, MAP_INSET, gridWidth - MAP_INSET, gridHeight - MAP_BOTTOM)

    /** HP, zenny and folder. */
    val boxes = List(BOXES) { index ->
        val boxWidth = (gridWidth - 2 * BOX_INSET - (BOXES - 1) * BOX_GAP) / BOXES
        val left = BOX_INSET + index * (boxWidth + BOX_GAP)
        area(left, gridHeight - BOX_TOP, left + boxWidth, gridHeight - BOX_BOTTOM)
    }

    // The folder screen; the pictures' pixels are whole view pixels, so their size sets the one of the card
    val picture = run {
        val scale = (PICTURE_UNITS * unit / PICTURE_WIDTH + SCALE_ROUNDING).toInt().coerceAtLeast(1)
        val left = px(CONTENT_INSET + CARD_PADDING)
        val top = px(CONTENT_INSET + CARD_PADDING + CARD_LINE)
        GbaCompanionArea(left, top, left + PICTURE_WIDTH * scale, top + PICTURE_HEIGHT * scale)
    }
    val card = GbaCompanionArea(px(CONTENT_INSET), px(CONTENT_INSET), picture.right + px(CARD_PADDING), picture.bottom + px(CARD_LINE + CARD_PADDING))
    val description = GbaCompanionArea(card.left, card.bottom + px(CARD_GAP), card.right, px(gridHeight - CONTENT_BOTTOM))

    /** As [fontPixel], but the longest name fits beside "Used", and the longest line in the description. */
    val cardFontPixel = min(fontPixel, picture.width / LONGEST_NAME_LINE).coerceAtLeast(1)
    val chips = GbaCompanionArea(card.right + px(CHIPS_GAP), px(CONTENT_INSET), px(gridWidth - CONTENT_INSET), px(gridHeight - CONTENT_BOTTOM))

    // From one cell to the next, with the gap between them
    private val cellGap = CELL_GAP * unit
    private val firstCellLeft = chips.left + px(CHIPS_PADDING)
    private val firstCellTop = chips.top + px(CHIPS_PADDING)
    private val columnWidth = (chips.width - 2 * px(CHIPS_PADDING) + cellGap) / GbaCompanionFolder.COLUMNS
    private val rowHeight = (chips.height - 2 * px(CHIPS_PADDING) + cellGap) / GbaCompanionFolder.ROWS

    /** View pixels for each pixel of the cells' icons. */
    val iconScale = run {
        val cell = getCell(0)
        val besideLetter = cell.width - (2 * CELL_EDGE + ICON_GAP) * unit - LETTER_WIDTH * fontPixel
        (min(besideLetter, cell.height * MOST_OF_CELL) / ICON_SIZE).toInt().coerceAtLeast(1)
    }

    fun px(units: Float) = (units * unit).roundToInt()

    fun getCell(slot: Int): GbaCompanionArea {
        val left = firstCellLeft + slot % GbaCompanionFolder.COLUMNS * columnWidth
        val top = firstCellTop + slot / GbaCompanionFolder.COLUMNS * rowHeight
        return GbaCompanionArea(left.roundToInt(), top.roundToInt(), (left + columnWidth - cellGap).roundToInt(), (top + rowHeight - cellGap).roundToInt())
    }

    /** The folder slot at a touch while the folder is open, without dead gaps between the cells; null beside them. */
    fun findSlot(x: Float, y: Float): Int? {
        if (x < chips.left || x >= chips.right || y < chips.top || y >= chips.bottom) {
            return null
        }
        val column = ((x - firstCellLeft + cellGap / 2) / columnWidth).toInt().coerceIn(0, GbaCompanionFolder.COLUMNS - 1)
        val row = ((y - firstCellTop + cellGap / 2) / rowHeight).toInt().coerceIn(0, GbaCompanionFolder.ROWS - 1)
        return row * GbaCompanionFolder.COLUMNS + column
    }

    /** Whether a touch is on the folder's box, which takes the lower panel's end as well. */
    fun isFolderBox(x: Float, y: Float) = x >= (boxes[FOLDER_BOX - 1].right + boxes[FOLDER_BOX].left) / 2f && y >= statsPanel.top

    private fun area(left: Float, top: Float, right: Float, bottom: Float) = GbaCompanionArea(px(left), px(top), px(right), px(bottom))

    companion object {
        const val FOLDER_BOX = 2
        const val ICON_SIZE = 16
        const val PICTURE_WIDTH = 64
        const val PICTURE_HEIGHT = 56

        // In units: the smallest grid, then distances from the view's edges, those to a bottom or for the lower panel from the lower one
        private const val GRID_WIDTH = 320f
        private const val GRID_HEIGHT = 240f
        private const val PANEL_INSET = 4f
        private const val MAIN_PANEL_BOTTOM = 53f
        private const val MAP_INSET = 14f
        private const val MAP_BOTTOM = 62f
        private const val STATS_PANEL_TOP = 48f
        private const val BOX_INSET = 14f
        private const val BOX_TOP = 38f
        private const val BOX_BOTTOM = 14f
        private const val CONTENT_INSET = 12f
        private const val CONTENT_BOTTOM = 61f

        // Sizes and gaps
        const val CARD_LINE = 16f
        const val CELL_EDGE = 1f
        const val ICON_GAP = 1f
        private const val BOXES = 3
        private const val BOX_GAP = 6f
        private const val PICTURE_UNITS = 80f
        private const val CARD_PADDING = 4f
        private const val CARD_GAP = 4f
        private const val CHIPS_GAP = 5f
        private const val CHIPS_PADDING = 3f
        private const val CELL_GAP = 2f
        private const val FONT_PIXEL = 0.8f

        // A scale this close below a whole one is rounded up
        private const val SCALE_ROUNDING = 0.25f
        private const val MOST_OF_CELL = 0.75f

        // In the font's pixels
        private const val LONGEST_NAME_LINE = 104
        private const val LETTER_WIDTH = 9
    }
}
