package me.magnum.melonds.ui.common.pixel

import android.graphics.Bitmap
import androidx.annotation.ColorInt
import androidx.collection.LruCache
import androidx.compose.foundation.layout.Spacer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.constrainHeight
import androidx.compose.ui.unit.constrainWidth
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.view.PixelArt
import me.magnum.melonds.ui.common.view.PixelColors
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelMask
import me.magnum.melonds.ui.common.view.PixelShading
import kotlin.math.ceil
import kotlin.math.floor
import android.graphics.Color as AndroidColor

internal const val LIP = PixelArt.SIXTEEN_BIT_LIP
internal const val TRAVEL = PixelArt.SIXTEEN_BIT_TRAVEL

/** One cell in whole device pixels, rounded down as PixelButtonPainter does, so cells never blur. */
internal fun Density.pixelCellPx(): Int = pixelCellPx(density)

/** [Density.pixelCellPx] for Views, from the display's [density]. */
internal fun pixelCellPx(density: Float): Int = floor(PixelArt.SIXTEEN_BIT_CELL_DP * density).toInt().coerceAtLeast(1)

@Composable
@ReadOnlyComposable
internal fun currentPixelCellPx(): Int = LocalDensity.current.pixelCellPx()

// Every tile keeps a one-cell margin inside its bounds for the focus ring, so focus never moves anything or gets clipped
internal const val FOCUS_MARGIN = 1

/** [cells] whole cells in dp, for sizes and spacing that should land on the cell grid. */
@Composable
@ReadOnlyComposable
internal fun cellsDp(cells: Int): Dp = with(LocalDensity.current) { (cells * pixelCellPx()).toDp() }

private val TOUCH_TARGET = 48.dp

/** The fewest cells a tile needs across to be an easy touch target. */
@Composable
@ReadOnlyComposable
internal fun touchTargetCells(): Int = with(LocalDensity.current) { ceil(TOUCH_TARGET.toPx() / pixelCellPx()).toInt() }

/** The whole cells that fit a box, centered in it, with their [cell] size and top-left corner in device pixels. */
internal class PixelGrid(val cell: Int, val columns: Int, val rows: Int, val left: Int, val top: Int) {
    val tileColumns get() = columns - 2 * FOCUS_MARGIN
    val tileRows get() = rows - 2 * FOCUS_MARGIN
    val fitsTile get() = tileColumns >= MIN_TILE_COLUMNS && tileRows >= MIN_TILE_ROWS
}

internal fun Density.pixelGrid(size: Size): PixelGrid {
    val cell = pixelCellPx()
    val width = size.width.toInt()
    val height = size.height.toInt()
    val columns = width / cell
    val rows = height / cell
    return PixelGrid(cell, columns, rows, (width - columns * cell) / 2, (height - rows * cell) / 2)
}

/** A bitmap with one pixel per cell, to be drawn scaled up by [drawCells]. */
internal inline fun cellBitmap(columns: Int, rows: Int, color: (x: Int, y: Int) -> Int): ImageBitmap = cellAndroidBitmap(columns, rows, color).asImageBitmap()

/** [cellBitmap] for Views, which draw it scaled up without filtering. */
internal inline fun cellAndroidBitmap(columns: Int, rows: Int, color: (x: Int, y: Int) -> Int): Bitmap {
    val pixels = IntArray(columns * rows) { color(it % columns, it / columns) }
    return Bitmap.createBitmap(pixels, columns, rows, Bitmap.Config.ARGB_8888)
}

/** Draws a [cellBitmap] on [grid] with its top-left at ([column], [row]), unfiltered so cells stay sharp. */
internal fun DrawScope.drawCells(bitmap: ImageBitmap, grid: PixelGrid, column: Int = 0, row: Int = 0) {
    drawImage(
        image = bitmap,
        dstOffset = IntOffset(grid.left + column * grid.cell, grid.top + row * grid.cell),
        dstSize = IntSize(bitmap.width * grid.cell, bitmap.height * grid.cell),
        filterQuality = FilterQuality.None,
    )
}

/** Adds a [columns] by [rows] rectangle with its corner cells cut, the shape of every pixel tile. */
internal fun PixelMask.addNotchedRect(left: Int, top: Int, columns: Int, rows: Int) {
    for (y in 0 until rows) {
        for (x in 0 until columns) {
            val isCorner = (x == 0 || x == columns - 1) && (y == 0 || y == rows - 1)
            if (!isCorner) this[left + x, top + y] = true
        }
    }
}

/** A 16-bit tile's face and lip, one pixel per cell; the pressed look is only drawn once a press needs it. */
internal class TileBitmaps(columns: Int, rows: Int, colors: PixelColors) {
    val normal = tileBitmap(columns, rows, colors, pressed = false)
    val pressed by lazy(LazyThreadSafetyMode.NONE) { tileBitmap(columns, rows, colors, pressed = true) }
}

private fun tileBitmap(columns: Int, rows: Int, colors: PixelColors, pressed: Boolean): ImageBitmap {
    val mask = PixelMask(columns, rows)
    mask.addNotchedRect(0, 0, columns, rows - LIP)
    val shading = PixelShading(true, LIP, mask, mask.interior())
    val drop = if (pressed) TRAVEL else 0
    return cellBitmap(columns, rows) { x, y ->
        val face = shading.shapeColor(colors, x, y - drop, pressed)
        if (face != AndroidColor.TRANSPARENT) face else shading.lipColor(colors, x, y)
    }
}

/** The stepped controller-focus ring in a tile's focus margin, one pixel per cell. */
internal fun focusRingBitmap(columns: Int, rows: Int, color: Color): ImageBitmap {
    val shape = PixelMask(columns, rows)
    shape.addNotchedRect(FOCUS_MARGIN, FOCUS_MARGIN, columns - 2 * FOCUS_MARGIN, rows - 2 * FOCUS_MARGIN)
    val argb = color.toArgb()
    return cellBitmap(columns, rows) { x, y ->
        val touchesShape = shape[x - 1, y] || shape[x + 1, y] || shape[x, y - 1] || shape[x, y + 1]
        if (!shape[x, y] && touchesShape) argb else AndroidColor.TRANSPARENT
    }
}

/** A flat focus band in [colors]' base, its corners cut in two-cell steps and its bottom cell row in their shadow, one pixel per cell. */
internal fun focusBandBitmap(columns: Int, rows: Int, colors: PixelColors): ImageBitmap = focusBandAndroidBitmap(columns, rows, colors).asImageBitmap()

/** [focusBandBitmap] for Views. */
internal fun focusBandAndroidBitmap(columns: Int, rows: Int, colors: PixelColors): Bitmap {
    return cellAndroidBitmap(columns, rows) { x, y ->
        val fromCorner = minOf(x, columns - 1 - x) + minOf(y, rows - 1 - y)
        when {
            fromCorner < 2 -> AndroidColor.TRANSPARENT
            y == rows - 1 -> colors.shadow
            else -> colors.base
        }
    }
}

/** The bitmaps that equal tiles, focus rings, focus bands, cartridges and icons share, so a scrolling list draws them once; only for the main thread. */
internal class PixelTileCache {
    private data class TileKey(val columns: Int, val rows: Int, val colors: PixelColors)
    private data class RingKey(val columns: Int, val rows: Int, val color: Color)
    private data class IconKey(val icon: PixelIcon, val ink: PixelInk, val scale: Int)
    private data class BandKey(val columns: Int, val rows: Int, val colors: PixelColors)
    private data class CartridgeKey(val shape: CartridgeShape, val colors: PixelColors)

    private val tiles = LruCache<TileKey, TileBitmaps>(MAX_SIZES)
    private val rings = LruCache<RingKey, ImageBitmap>(MAX_SIZES)
    private val icons = LruCache<IconKey, ImageBitmap>(MAX_SIZES)
    private val bands = LruCache<BandKey, ImageBitmap>(MAX_SIZES)
    private val cartridges = LruCache<CartridgeKey, ImageBitmap>(MAX_SIZES)

    fun tile(columns: Int, rows: Int, colors: PixelColors): TileBitmaps {
        val key = TileKey(columns, rows, colors)
        return tiles.get(key) ?: TileBitmaps(columns, rows, colors).also { tiles.put(key, it) }
    }

    fun focusRing(columns: Int, rows: Int, color: Color): ImageBitmap {
        val key = RingKey(columns, rows, color)
        return rings.get(key) ?: focusRingBitmap(columns, rows, color).also { rings.put(key, it) }
    }

    fun icon(icon: PixelIcon, ink: PixelInk, scale: Int): ImageBitmap {
        val key = IconKey(icon, ink, scale)
        return icons.get(key) ?: iconBitmap(icon, ink, scale).also { icons.put(key, it) }
    }

    fun focusBand(columns: Int, rows: Int, colors: PixelColors): ImageBitmap {
        val key = BandKey(columns, rows, colors)
        return bands.get(key) ?: focusBandBitmap(columns, rows, colors).also { bands.put(key, it) }
    }

    fun cartridge(shape: CartridgeShape, colors: PixelColors): ImageBitmap {
        val key = CartridgeKey(shape, colors)
        return cartridges.get(key) ?: cartridgeBitmap(shape, colors).also { cartridges.put(key, it) }
    }

    private companion object {
        const val MAX_SIZES = 32
    }
}

/** Draws a raised 16-bit tile in [colors] inside this box's focus margin, lip included, with its face lowered while [pressed]. */
internal fun Modifier.pixelTile(colors: PixelColors, cache: PixelTileCache, pressed: () -> Boolean): Modifier = drawWithCache {
    val grid = pixelGrid(size)
    val bitmaps = if (grid.fitsTile) cache.tile(grid.tileColumns, grid.tileRows, colors) else null
    onDrawBehind {
        if (bitmaps != null) drawCells(if (pressed()) bitmaps.pressed else bitmaps.normal, grid, FOCUS_MARGIN, FOCUS_MARGIN)
    }
}

/** Insets content to a tile's face, inside the margin and outline and above the lip, and lowers it with the face while [pressed]. */
internal fun Modifier.pixelTileInset(pressed: () -> Boolean): Modifier = layout { measurable, constraints ->
    val cell = pixelCellPx()
    val inset = (FOCUS_MARGIN + 1) * cell
    val horizontal = 2 * inset
    val vertical = 2 * inset + LIP * cell
    val placeable = measurable.measure(constraints.shrunkToCells(cell, horizontal, vertical))
    fun wholeCells(size: Int) = (size + cell - 1) / cell * cell
    val width = constraints.constrainWidth(wholeCells(placeable.width + horizontal))
    val height = constraints.constrainHeight(wholeCells(placeable.height + vertical))
    layout(width, height) {
        // Centered on the face as pixelTile places it, with the centering rounded down to whole cells to stay on the grid
        val columns = width / cell
        val rows = height / cell
        val faceWidth = columns * cell - horizontal
        val faceHeight = rows * cell - vertical
        val x = (width - columns * cell) / 2 + inset + floorToCell((faceWidth - placeable.width) / 2, cell)
        val y = (height - rows * cell) / 2 + inset + floorToCell((faceHeight - placeable.height) / 2, cell)
        placeable.place(x, y + if (pressed()) TRAVEL * cell else 0)
    }
}

private fun floorToCell(offset: Int, cell: Int) = Math.floorDiv(offset, cell) * cell

/** [alignment] with its offset rounded down to whole cells, so aligned tile content stays on the cell grid. */
internal class CellAlignment(private val alignment: Alignment, private val cell: Int) : Alignment {
    override fun align(size: IntSize, space: IntSize, layoutDirection: LayoutDirection): IntOffset {
        val offset = alignment.align(size, space, layoutDirection)
        return IntOffset(floorToCell(offset.x, cell), floorToCell(offset.y, cell))
    }
}

/** [alignment] snapped to the current cell size. */
@Composable
internal fun rememberCellAlignment(alignment: Alignment): Alignment {
    val cell = currentPixelCellPx()
    return remember(alignment, cell) { CellAlignment(alignment, cell) }
}

// The space left for content once a tile's insets are taken off sizes rounded down to whole cells
private fun Constraints.shrunkToCells(cell: Int, horizontal: Int, vertical: Int): Constraints {
    fun inner(size: Int, inset: Int) = (size / cell * cell - inset).coerceAtLeast(0)
    val maxWidth = if (hasBoundedWidth) inner(maxWidth, horizontal) else Constraints.Infinity
    val maxHeight = if (hasBoundedHeight) inner(maxHeight, vertical) else Constraints.Infinity
    return Constraints(inner(minWidth, horizontal).coerceAtMost(maxWidth), maxWidth, inner(minHeight, vertical).coerceAtMost(maxHeight), maxHeight)
}

/** Asks for [columns] by [rows] cells, within what the parent allows. */
internal fun Modifier.cellSize(columns: Int, rows: Int): Modifier = layout { measurable, constraints ->
    val cell = pixelCellPx()
    val width = constraints.constrainWidth(columns * cell)
    val height = constraints.constrainHeight(rows * cell)
    val placeable = measurable.measure(Constraints.fixed(width, height))
    layout(width, height) { placeable.place(0, 0) }
}

/** Draws a [cellBitmap] centered in this box on whole cells, or nothing when the box is too small for it. */
internal fun Modifier.drawCellsCentered(bitmap: ImageBitmap): Modifier = drawWithCache {
    val cell = pixelCellPx()
    val width = size.width.toInt()
    val height = size.height.toInt()
    val fits = bitmap.width * cell <= width && bitmap.height * cell <= height
    val left = floorToCell((width - bitmap.width * cell) / 2, cell)
    val top = floorToCell((height - bitmap.height * cell) / 2, cell)
    val grid = PixelGrid(cell, bitmap.width, bitmap.height, left, top)
    onDrawBehind {
        if (fits) drawCells(bitmap, grid)
    }
}

/** Draws the stepped controller-focus ring in [color] in a tile's focus margin while [focused]; put it before any alpha. */
internal fun Modifier.pixelFocusOutline(focused: Boolean, color: Color, cache: PixelTileCache): Modifier {
    if (!focused) return this
    return drawWithCache {
        val grid = pixelGrid(size)
        if (!grid.fitsTile) return@drawWithCache onDrawBehind {}
        val ring = cache.focusRing(grid.columns, grid.rows, color)
        onDrawBehind { drawCells(ring, grid) }
    }
}

/** Draws a flat [focusBandBitmap] in [colors] over the whole cells of this box. */
internal fun Modifier.pixelFocusBand(colors: PixelColors, cache: PixelTileCache): Modifier = drawWithCache {
    val grid = pixelGrid(size)
    val band = if (grid.columns >= MIN_BAND_CELLS && grid.rows >= MIN_BAND_CELLS) cache.focusBand(grid.columns, grid.rows, colors) else null
    onDrawBehind {
        if (band != null) drawCells(band, grid)
    }
}

/** Draws [icon] in [ink] with its one-cell drop shadow, [scale] cells per icon pixel. */
@Composable
fun PixelIconImage(icon: PixelIcon, modifier: Modifier = Modifier, ink: PixelInk = LocalPixelInk.current, scale: Int = 1) {
    val cache = LocalPixelTileCache.current
    val bitmap = remember(icon, ink, scale, cache) { cache.icon(icon, ink, scale.coerceAtLeast(1)) }
    val drawing = remember(bitmap) { Modifier.drawCellsCentered(bitmap) }
    Spacer(modifier.cellSize(bitmap.width, bitmap.height).then(drawing))
}

private fun iconBitmap(icon: PixelIcon, ink: PixelInk, scale: Int): ImageBitmap = iconAndroidBitmap(icon, ink.color.toArgb(), ink.shadow?.toArgb(), scale).asImageBitmap()

/** [icon] in [inkColor] with its one-cell drop shadow in [shadowColor], if any, [scale] cells per icon pixel and one pixel per cell. */
internal fun iconAndroidBitmap(icon: PixelIcon, @ColorInt inkColor: Int, @ColorInt shadowColor: Int?, scale: Int = 1): Bitmap {
    val shadowCells = if (shadowColor != null) 1 else 0
    fun isInk(x: Int, y: Int) = x >= 0 && y >= 0 && x / scale < icon.width && y / scale < icon.height && icon[x / scale, y / scale]
    return cellAndroidBitmap(icon.width * scale + shadowCells, icon.height * scale + shadowCells) { x, y ->
        when {
            isInk(x, y) -> inkColor
            shadowColor != null && isInk(x - 1, y - 1) -> shadowColor
            else -> AndroidColor.TRANSPARENT
        }
    }
}

/** Takes every touch this layer's items don't, so nothing reaches what is under it. */
internal fun Modifier.blockTouchesBehind(): Modifier = pointerInput(Unit) {
    awaitPointerEventScope {
        while (true) {
            awaitPointerEvent()
        }
    }
}

// The smallest tile that still has a face inside its outline
private const val MIN_TILE_COLUMNS = 3
private const val MIN_TILE_ROWS = LIP + 3

// The smallest band whose cut corners keep every edge and the shadow row
private const val MIN_BAND_CELLS = 5
