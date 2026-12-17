package me.magnum.melonds.ui.common.pixel

import androidx.compose.ui.graphics.ImageBitmap
import me.magnum.melonds.ui.common.view.PixelColors
import kotlin.math.abs
import android.graphics.Color as AndroidColor

/** The game cartridges of the library grid, in cells: a DS card and a wider GBA cartridge, each with a label of [labelColumns] by [labelRows] cells at [labelLeft], [labelTop]. */
internal enum class CartridgeShape(val columns: Int, val rows: Int, val labelLeft: Int, val labelTop: Int, val labelColumns: Int, val labelRows: Int) {
    /** The top-right corner chamfered, one cell cut from the other corners, vertical grip lines at the top. */
    DS(52, 58, 5, 12, 42, 41) {
        override fun isInside(x: Int, y: Int) = (columns - 1 - x) + y >= 7 && minOf(x, columns - 1 - x) + minOf(y, rows - 1 - y) >= 1
        override fun isGrip(x: Int, y: Int) = y in 3..7 && x in 7..columns - 12 && x % 3 == 0
    },

    /** Corners rounded by two cells, a notch at the top center, two horizontal grip lines on each side of it. */
    GBA(66, 52, 6, 11, 54, 37) {
        override fun isInside(x: Int, y: Int) = minOf(x, columns - 1 - x) + minOf(y, rows - 1 - y) >= 2 && !(y < 3 && fromCenter(x) < 12)
        override fun isGrip(x: Int, y: Int) = (y == 5 || y == 7) && x in 9..columns - 10 && fromCenter(x) >= 14
    };

    abstract fun isInside(x: Int, y: Int): Boolean
    abstract fun isGrip(x: Int, y: Int): Boolean

    /** Twice the distance of column [x] from the center, so an even width needs no fractions. */
    protected fun fromCenter(x: Int) = abs(2 * x - (columns - 1))
}

/** What a cell of a cartridge shows. */
internal enum class CartridgePart { NONE, OUTLINE, GRIP, HIGHLIGHT, SHADOW, BASE, LABEL }

/** The part at cell ([x], [y]) of [shape]: outline on its edge cells and around the label, highlight on the first inner cells top and left, shadow on the last inner cells right and bottom. */
internal fun cartridgePart(shape: CartridgeShape, x: Int, y: Int): CartridgePart {
    fun inside(x: Int, y: Int) = x >= 0 && y >= 0 && x < shape.columns && y < shape.rows && shape.isInside(x, y)
    fun inner(x: Int, y: Int) = inside(x, y) && inside(x - 1, y) && inside(x + 1, y) && inside(x, y - 1) && inside(x, y + 1)
    val labelX = x - shape.labelLeft
    val labelY = y - shape.labelTop
    val inLabel = labelX in 0 until shape.labelColumns && labelY in 0 until shape.labelRows
    val onLabelEdge = inLabel && (labelX == 0 || labelY == 0 || labelX == shape.labelColumns - 1 || labelY == shape.labelRows - 1)
    return when {
        !inside(x, y) -> CartridgePart.NONE
        !inner(x, y) || onLabelEdge -> CartridgePart.OUTLINE
        inLabel -> CartridgePart.LABEL
        shape.isGrip(x, y) -> CartridgePart.GRIP
        !inner(x - 1, y) || !inner(x, y - 1) -> CartridgePart.HIGHLIGHT
        !inner(x + 1, y) || !inner(x, y + 1) -> CartridgePart.SHADOW
        else -> CartridgePart.BASE
    }
}

/** [shape] in [colors], one pixel per cell, with its label left clear for the game's art. */
internal fun cartridgeBitmap(shape: CartridgeShape, colors: PixelColors): ImageBitmap {
    return cellBitmap(shape.columns, shape.rows) { x, y ->
        when (cartridgePart(shape, x, y)) {
            CartridgePart.NONE, CartridgePart.LABEL -> AndroidColor.TRANSPARENT
            CartridgePart.OUTLINE -> colors.outline
            CartridgePart.GRIP -> colors.lip
            CartridgePart.HIGHLIGHT -> colors.highlight
            CartridgePart.SHADOW -> colors.shadow
            CartridgePart.BASE -> colors.base
        }
    }
}

/** Device pixels per cartridge cell for a grid column [columnPx] wide: the most whole pixels at which the widest cartridge fits, at least one. */
internal fun cartridgeScale(columnPx: Int): Int = (columnPx / CartridgeShape.entries.maxOf { it.columns }).coerceAtLeast(1)

/** The tallest cartridge in cells, the height every grid cell keeps for its cartridge so a row lines up at the bottom. */
internal val CARTRIDGE_SLOT_ROWS = CartridgeShape.entries.maxOf { it.rows }
