package me.magnum.melonds.ui.emulator.companion

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import androidx.annotation.StringRes
import androidx.core.graphics.get
import androidx.core.graphics.withClip
import androidx.core.graphics.withTranslation
import kotlin.math.roundToInt

/** The whole map or, after a tap, a closer look that follows the player, with the game's screen and a marker in its middle. */
internal class MapScreen<State : Any>(@param:StringRes private val description: Int, private val getMap: (State) -> CompanionMap) : CompanionScreen<State>() {
    private val mapPaint = Paint()
    private val target = Rect()
    private var isZoomed = false

    override fun getContent(state: State?) = state?.let(getMap)

    override fun describe(context: Context, state: State?) = context.getString(description)

    override fun click() {
        isZoomed = !isZoomed
        onChanged()
    }

    override fun draw(canvas: Canvas, painter: CompanionPainter, state: State?) {
        val area = layout.map
        painter.fill(canvas, area.inset(-layout.px(EDGE)), painter.theme.dark)
        val map = getContent(state) ?: return
        val bitmap = map.bitmap ?: return
        val playerX = map.placeX + SCREEN_WIDTH / 2
        val playerY = map.placeY + SCREEN_HEIGHT / 2
        val placement = if (isZoomed) {
            MapPlacement.zoomed(bitmap.width, bitmap.height, area.width, area.height, playerX, playerY)
        } else {
            MapPlacement.whole(bitmap.width, bitmap.height, area.width, area.height)
        }
        val scale = placement.scale
        canvas.withClip(area.left, area.top, area.right, area.bottom) {
            // The map's first tile is an empty one, so its color goes on around the map
            drawColor(bitmap[0, 0])
            withTranslation((area.left + placement.left).toFloat(), (area.top + placement.top).toFloat()) {
                target.set(0, 0, (bitmap.width * scale).roundToInt(), (bitmap.height * scale).roundToInt())
                // Only a map made smaller is smoothed, so that thin lines stay whole
                mapPaint.isFilterBitmap = scale < 1f
                drawBitmap(bitmap, null, target, mapPaint)
                drawScreenFrame(this, painter, map, scale)
                drawMarker(this, painter, playerX * scale, playerY * scale)
            }
        }
    }

    private fun drawScreenFrame(canvas: Canvas, painter: CompanionPainter, map: CompanionMap, scale: Float) {
        val paint = painter.shapePaint
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = layout.unit
        paint.color = Color.WHITE
        canvas.drawRect(map.placeX * scale, map.placeY * scale, (map.placeX + SCREEN_WIDTH) * scale, (map.placeY + SCREEN_HEIGHT) * scale, paint)
        paint.style = Paint.Style.FILL
    }

    private fun drawMarker(canvas: Canvas, painter: CompanionPainter, x: Float, y: Float) {
        val paint = painter.shapePaint
        for ((size, color) in listOf(3.5f to painter.theme.dark, 2.5f to painter.theme.marker)) {
            val reach = size * layout.unit
            paint.color = color
            canvas.drawRect(x - reach, y - reach, x + reach, y + reach, paint)
        }
    }

    private companion object {
        const val SCREEN_WIDTH = 240
        const val SCREEN_HEIGHT = 160

        // In units
        const val EDGE = 2f
    }
}
