package me.magnum.melonds.ui.common.view

import android.graphics.Color

/** A grid of in or out cells; cells outside the grid read as out. */
internal class PixelMask(val width: Int, val height: Int) {
    private val cells = BooleanArray(width * height)

    operator fun get(x: Int, y: Int): Boolean {
        return x in 0 until width && y in 0 until height && cells[y * width + x]
    }

    operator fun set(x: Int, y: Int, value: Boolean) {
        if (x in 0 until width && y in 0 until height) {
            cells[y * width + x] = value
        }
    }

    /** Calls [action] with every cell's position, row by row. */
    inline fun forEachCell(action: (x: Int, y: Int) -> Unit) {
        for (y in 0 until height) {
            for (x in 0 until width) {
                action(x, y)
            }
        }
    }

    /** Sets every cell to what [value] gives for its position, row by row. */
    inline fun fill(value: (x: Int, y: Int) -> Boolean) {
        forEachCell { x, y -> this[x, y] = value(x, y) }
    }

    /** The cells whose four neighbors are also in. */
    fun interior(): PixelMask {
        val interior = PixelMask(width, height)
        interior.fill { x, y -> this[x, y] && this[x - 1, y] && this[x + 1, y] && this[x, y - 1] && this[x, y + 1] }
        return interior
    }
}

/** The shading rules of a pixel-art shape on its cell grid, shared by the controller buttons and the pixel UI; [mask] needs [lip] spare rows. */
internal class PixelShading(private val sixteenBit: Boolean, private val lip: Int, private val mask: PixelMask, private val interior: PixelMask) {

    /** The lip's color at a cell, transparent outside the lip. */
    fun lipColor(colors: PixelColors, x: Int, y: Int): Int {
        if (!isLip(x, y)) return Color.TRANSPARENT
        if (!sixteenBit) return colors.outline
        // 16-bit lips are outlined where they meet empty space
        return if (!isButton(x, y + 1) || !isButton(x - 1, y) || !isButton(x + 1, y)) colors.outline else colors.lip
    }

    /** The shape's color at a cell: outline, bevel, glint and dither, transparent outside the shape. */
    fun shapeColor(colors: PixelColors, x: Int, y: Int, pressed: Boolean): Int {
        if (!mask[x, y]) return Color.TRANSPARENT
        if (!interior[x, y]) return colors.outline

        if (!sixteenBit) {
            val topLeft = !interior[x, y - 1] || !interior[x - 1, y]
            val bottomRight = !interior[x, y + 1] || !interior[x + 1, y]
            return when {
                topLeft && !bottomRight -> if (pressed) colors.shadow else colors.highlight
                bottomRight && !topLeft -> if (pressed) colors.highlight else colors.shadow
                else -> colors.base
            }
        }

        val up = distance(x, y, 0, -1)
        val toLeft = distance(x, y, -1, 0)
        val isDitherCell = (x + y) % 2 == 0
        if (pressed) {
            return if (up <= 2 || toLeft == 1 || (up == 3 && isDitherCell)) colors.lip else colors.shadow
        }
        val down = distance(x, y, 0, 1)
        val toRight = distance(x, y, 1, 0)
        return when {
            (up == 2 && toLeft in 2..4) || (up == 3 && toLeft == 2) -> colors.glint
            down <= 2 || toRight == 1 || (down == 3 && isDitherCell) -> colors.shadow
            up <= 2 || toLeft == 1 -> colors.highlight
            else -> colors.base
        }
    }

    // How many steps it takes to reach a cell that isn't interior, where a cell touching the outline counts 1 and no rule looks past FAR
    private fun distance(x: Int, y: Int, dx: Int, dy: Int): Int {
        var steps = 1
        while (steps < FAR && interior[x + dx * steps, y + dy * steps]) {
            steps++
        }
        return steps
    }

    // The lip is the shape moved down by 1 to lip cells, wherever the shape itself isn't
    private fun isLip(x: Int, y: Int): Boolean {
        if (mask[x, y]) return false
        for (depth in 1..lip) {
            if (mask[x, y - depth]) return true
        }
        return false
    }

    private fun isButton(x: Int, y: Int) = mask[x, y] || isLip(x, y)

    private companion object {
        const val FAR = 5
    }
}
