package me.magnum.melonds.ui.emulator.gbamascot

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.os.Build
import android.view.View
import androidx.core.graphics.get
import androidx.core.graphics.withClip
import androidx.core.graphics.withTranslation
import me.magnum.melonds.ui.common.pixel.PIXEL_FONT
import me.magnum.melonds.ui.common.pixel.UNITS_PER_EM
import me.magnum.melonds.ui.common.pixel.UNITS_PER_FONT_PIXEL
import me.magnum.melonds.ui.common.pixel.snappedPixelFontPx
import kotlin.math.min
import kotlin.math.roundToInt

/** The first Mega Man Battle Network's map, HP and zenny in the look of its menus, laid out on a grid of at least 320x240 units that fills the view. */
@SuppressLint("ViewConstructor") // Only made in code
internal class GbaCompanionView(context: Context) : View(context) {
    private val shapePaint = Paint()
    private val mapPaint = Paint()
    private val textPaint = Paint().apply { typeface = context.resources.getFont(PIXEL_FONT) }
    private val textBounds = Rect()
    private val mapArea = Rect()
    private val target = Rect()
    private var unit = 1f
    private var gridWidth = GRID_WIDTH
    private var gridHeight = GRID_HEIGHT
    private var frame: GbaCompanionFrame? = null
    private var isZoomed = false

    init {
        setBackgroundColor(BACKDROP)
        isFocusable = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            requestedFrameRate = MAX_FPS
        }
    }

    fun show(newFrame: GbaCompanionFrame) {
        frame = newFrame
        invalidate()
    }

    /** Changes between the whole map and a closer look that follows the player. */
    fun toggleZoom() {
        isZoomed = !isZoomed
        invalidate()
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        super.onSizeChanged(width, height, oldWidth, oldHeight)
        unit = min(width / GRID_WIDTH, height / GRID_HEIGHT)
        gridWidth = width / unit
        gridHeight = height / unit
        textPaint.textSize = snappedPixelFontPx(unit * UNITS_PER_EM / UNITS_PER_FONT_PIXEL)
        textPaint.getTextBounds("0", 0, 1, textBounds)
        setGridRect(mapArea, MAP_INSET, MAP_INSET, gridWidth - MAP_INSET, gridHeight - MAP_BOTTOM)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        drawPanel(canvas, PANEL_INSET, gridHeight - MAP_PANEL_BOTTOM)
        drawGridRect(canvas, MAP_INSET - 2, MAP_INSET - 2, gridWidth - MAP_INSET + 2, gridHeight - MAP_BOTTOM + 2, DARK)
        drawMap(canvas)

        drawPanel(canvas, gridHeight - STATS_PANEL_TOP, gridHeight - PANEL_INSET)
        val stats = frame?.takeIf { it.maxHp > 0 }
        val boxWidth = (gridWidth - 2 * MAP_INSET - BOX_GAP) / 2
        drawBox(canvas, MAP_INSET, boxWidth, "HP", stats?.let { "${it.hp}/${it.maxHp}" }, Color.WHITE)
        drawBox(canvas, gridWidth - MAP_INSET - boxWidth, boxWidth, "Zenny", stats?.zenny?.toString(), ZENNY)
    }

    private fun drawPanel(canvas: Canvas, top: Float, bottom: Float) {
        val right = gridWidth - PANEL_INSET
        drawGridRect(canvas, PANEL_INSET, top, right, bottom, FRAME_EDGE)
        drawGridRect(canvas, PANEL_INSET + 1, top + 1, right - 1, bottom - 1, FRAME)
        drawGridRect(canvas, PANEL_INSET + 4, top + 4, right - 4, bottom - 4, FRAME_EDGE)
        drawGridRect(canvas, PANEL_INSET + 5, top + 5, right - 5, bottom - 5, SLATE)
    }

    private fun drawMap(canvas: Canvas) {
        val frame = frame ?: return
        val map = frame.map ?: return
        val playerX = frame.placeX + SCREEN_WIDTH / 2
        val playerY = frame.placeY + SCREEN_HEIGHT / 2
        val placement = if (isZoomed) {
            GbaCompanionPlacement.zoomed(map.width, map.height, mapArea.width(), mapArea.height(), playerX, playerY)
        } else {
            GbaCompanionPlacement.whole(map.width, map.height, mapArea.width(), mapArea.height())
        }
        val scale = placement.scale
        canvas.withClip(mapArea) {
            // The map's first tile is an empty one, so its color goes on around the map
            drawColor(map[0, 0])
            withTranslation((mapArea.left + placement.left).toFloat(), (mapArea.top + placement.top).toFloat()) {
                target.set(0, 0, (map.width * scale).roundToInt(), (map.height * scale).roundToInt())
                // Only a map made smaller is smoothed, so that thin lines stay whole
                mapPaint.isFilterBitmap = scale < 1f
                drawBitmap(map, null, target, mapPaint)
                drawScreenFrame(this, frame, scale)
                drawMarker(this, playerX * scale, playerY * scale)
            }
        }
    }

    private fun drawScreenFrame(canvas: Canvas, frame: GbaCompanionFrame, scale: Float) {
        shapePaint.style = Paint.Style.STROKE
        shapePaint.strokeWidth = unit
        shapePaint.color = Color.WHITE
        canvas.drawRect(frame.placeX * scale, frame.placeY * scale, (frame.placeX + SCREEN_WIDTH) * scale, (frame.placeY + SCREEN_HEIGHT) * scale, shapePaint)
        shapePaint.style = Paint.Style.FILL
    }

    private fun drawMarker(canvas: Canvas, x: Float, y: Float) {
        shapePaint.color = DARK
        canvas.drawRect(x - 3.5f * unit, y - 3.5f * unit, x + 3.5f * unit, y + 3.5f * unit, shapePaint)
        shapePaint.color = MARKER
        canvas.drawRect(x - 2.5f * unit, y - 2.5f * unit, x + 2.5f * unit, y + 2.5f * unit, shapePaint)
    }

    /** One value beside its label, or a dash while it isn't known. */
    private fun drawBox(canvas: Canvas, left: Float, boxWidth: Float, label: String, value: String?, valueColor: Int) {
        val top = gridHeight - BOX_TOP
        drawGridRect(canvas, left, top, left + boxWidth, top + BOX_HEIGHT, DARK)
        val baseline = ((top + BOX_HEIGHT / 2) * unit + textBounds.height() / 2f).roundToInt().toFloat()
        drawText(canvas, label, (left + BOX_PADDING) * unit, baseline, LABEL)
        val text = value ?: "-"
        drawText(canvas, text, (left + boxWidth - BOX_PADDING) * unit - textPaint.measureText(text), baseline, valueColor)
    }

    private fun drawText(canvas: Canvas, text: String, x: Float, baseline: Float, color: Int) {
        canvas.drawText(text, x.roundToInt().toFloat(), baseline, textPaint.apply { this.color = color })
    }

    private fun drawGridRect(canvas: Canvas, left: Float, top: Float, right: Float, bottom: Float, color: Int) {
        shapePaint.color = color
        setGridRect(target, left, top, right, bottom)
        canvas.drawRect(target, shapePaint)
    }

    private fun setGridRect(rect: Rect, left: Float, top: Float, right: Float, bottom: Float) {
        rect.set((left * unit).roundToInt(), (top * unit).roundToInt(), (right * unit).roundToInt(), (bottom * unit).roundToInt())
    }

    private companion object {
        const val SCREEN_WIDTH = 240
        const val SCREEN_HEIGHT = 160
        const val MAX_FPS = 30f

        // In units: the smallest grid, then distances from the view's edges, those to a bottom or for the lower panel from the lower one
        const val GRID_WIDTH = 320f
        const val GRID_HEIGHT = 240f
        const val PANEL_INSET = 4f
        const val MAP_PANEL_BOTTOM = 53f
        const val MAP_INSET = 14f
        const val MAP_BOTTOM = 62f
        const val STATS_PANEL_TOP = 48f
        const val BOX_TOP = 36f
        const val BOX_HEIGHT = 20f
        const val BOX_GAP = 7f
        const val BOX_PADDING = 6f

        val BACKDROP = Color.rgb(255, 222, 239)
        val FRAME = Color.rgb(247, 140, 0)
        val FRAME_EDGE = Color.rgb(206, 90, 49)
        val SLATE = Color.rgb(90, 107, 107)
        val DARK = Color.rgb(49, 57, 57)
        val LABEL = Color.rgb(231, 231, 173)
        val ZENNY = Color.rgb(132, 255, 82)
        val MARKER = Color.rgb(239, 49, 74)
    }
}
