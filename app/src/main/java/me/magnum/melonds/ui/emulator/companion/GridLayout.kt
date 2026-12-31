package me.magnum.melonds.ui.emulator.companion

import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/** What a grid has room for: the icons and the card's picture in the game's pixels, the widest label, name and name beside "Used" in the font's. */
internal class GridFormat(
    val columns: Int,
    val rows: Int,
    val iconSize: Int,
    val labelWidth: Int,
    val pictureWidth: Int,
    val pictureHeight: Int,
    val nameWidth: Int,
    val usedNameWidth: Int,
) {
    val size = columns * rows
}

/** Where the parts of a GridScreen are: the card at the left, the cells at the right. */
internal class GridLayout(private val layout: CompanionLayout, private val format: GridFormat) {
    /** The card's picture, whose pixels are whole view pixels, so its size sets the one of the card. */
    val picture = run {
        val scale = (PICTURE_UNITS * layout.unit / format.pictureWidth + SCALE_ROUNDING).toInt().coerceAtLeast(1)
        val left = layout.px(layout.gridInset + CARD_PADDING)
        val top = layout.px(layout.gridInset + CARD_PADDING + CARD_LINE)
        CompanionArea(left, top, left + format.pictureWidth * scale, top + format.pictureHeight * scale)
    }

    /** As the other text's, but the longest line fits, unless the picture is too small for even the smallest text. */
    val cardFontPixel = min(layout.fontPixel, picture.width / format.usedNameWidth).coerceAtLeast(1)
    val isUsedBesideName = format.usedNameWidth * cardFontPixel <= picture.width

    // Wider than its picture only where that is too small for a name
    val card = CompanionArea(
        layout.grid.left,
        layout.grid.top,
        max(picture.right, picture.left + format.nameWidth * cardFontPixel) + layout.px(CARD_PADDING),
        picture.bottom + layout.px(CARD_LINE + CARD_PADDING),
    )
    val description = CompanionArea(card.left, card.bottom + layout.px(CARD_GAP), card.right, layout.grid.bottom)

    /** Behind all cells. */
    val cells = CompanionArea(card.right + layout.px(CELLS_GAP), layout.grid.top, layout.grid.right, layout.grid.bottom)

    // From one cell to the next, with the gap between them
    private val cellGap = CELL_GAP * layout.unit
    private val firstCellLeft = cells.left + layout.px(CELLS_PADDING)
    private val firstCellTop = cells.top + layout.px(CELLS_PADDING)
    private val columnWidth = (cells.width - 2 * layout.px(CELLS_PADDING) + cellGap) / format.columns
    private val rowHeight = (cells.height - 2 * layout.px(CELLS_PADDING) + cellGap) / format.rows

    /** View pixels for each pixel of the cells' icons. */
    val iconScale = run {
        val cell = getCell(0)
        val besideLabel = cell.width - (2 * CELL_EDGE + ICON_GAP) * layout.unit - format.labelWidth * layout.fontPixel
        (min(besideLabel, cell.height * MOST_OF_CELL) / format.iconSize).toInt().coerceAtLeast(1)
    }

    fun getCell(index: Int): CompanionArea {
        val left = firstCellLeft + index % format.columns * columnWidth
        val top = firstCellTop + index / format.columns * rowHeight
        return CompanionArea(left.roundToInt(), top.roundToInt(), (left + columnWidth - cellGap).roundToInt(), (top + rowHeight - cellGap).roundToInt())
    }

    /** The index of the cell at a touch, without dead gaps between the cells; null beside them. */
    fun findCell(x: Float, y: Float): Int? {
        if (x < cells.left || x >= cells.right || y < cells.top || y >= cells.bottom) {
            return null
        }
        val column = ((x - firstCellLeft + cellGap / 2) / columnWidth).toInt().coerceIn(0, format.columns - 1)
        val row = ((y - firstCellTop + cellGap / 2) / rowHeight).toInt().coerceIn(0, format.rows - 1)
        return row * format.columns + column
    }

    companion object {
        // In units
        const val CARD_LINE = 16f
        const val CELL_EDGE = 1f
        const val ICON_GAP = 1f
        private const val PICTURE_UNITS = 80f
        private const val CARD_PADDING = 4f
        private const val CARD_GAP = 4f
        private const val CELLS_GAP = 5f
        private const val CELLS_PADDING = 3f
        private const val CELL_GAP = 2f

        // A scale this close below a whole one is rounded up
        private const val SCALE_ROUNDING = 0.25f
        private const val MOST_OF_CELL = 0.75f
    }
}
