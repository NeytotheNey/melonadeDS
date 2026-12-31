package me.magnum.melonds.ui.emulator.gbamascot

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.os.Build
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.View
import androidx.core.graphics.get
import androidx.core.graphics.withClip
import androidx.core.graphics.withTranslation
import androidx.core.view.ViewCompat
import me.magnum.melonds.R
import kotlin.math.roundToInt

/** The first Mega Man Battle Network's map or, by itself in a battle, chip folder, HP and zenny in the look of its menus. A tap that isn't on the folder's box or a chip is a click. */
@SuppressLint("ViewConstructor") // Only made in code
internal class GbaCompanionView(context: Context, private val onFolderToggled: (isOpen: Boolean) -> Unit) : View(context) {
    private val painter = GbaCompanionPainter(context)
    private val folderPainter = GbaCompanionFolderPainter(painter)
    private val mapPaint = Paint()
    private val target = Rect()
    private var layout = GbaCompanionLayout(0, 0)
    private var frame: GbaCompanionFrame? = null
    private var isZoomed = false
    private var isFolderOpen = false
    private val battleSwitch = GbaCompanionBattleSwitch()
    private var pickedSlot = 0

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(event: MotionEvent) = true

        override fun onSingleTapUp(event: MotionEvent): Boolean {
            tap(event.x, event.y)
            return true
        }
    }).apply {
        setIsLongpressEnabled(false)
        // The listener above is one for double taps too, which would swallow the second of two quick taps
        setOnDoubleTapListener(null)
    }

    init {
        setBackgroundColor(GbaCompanionPainter.BACKDROP)
        isFocusable = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            requestedFrameRate = MAX_FPS
        }
        ViewCompat.addAccessibilityAction(this, context.getString(R.string.companion_switch_screen)) { _, _ ->
            switchByPlayer()
            true
        }
        ViewCompat.addAccessibilityAction(this, context.getString(R.string.companion_next_chip)) { _, _ ->
            if (isFolderOpen) {
                pick((pickedSlot + 1) % GbaCompanionFolder.SIZE)
            }
            isFolderOpen
        }
        updateDescription()
    }

    fun show(newFrame: GbaCompanionFrame) {
        val oldFrame = frame
        frame = newFrame
        val shouldFolderBeOpen = battleSwitch.update(newFrame.isInBattle, isFolderOpen)
        if (shouldFolderBeOpen != isFolderOpen) {
            setFolderOpen(shouldFolderBeOpen)
            return
        }
        val hasOnlyMapChanged = oldFrame != null && newFrame == oldFrame.copy(map = newFrame.map, placeX = newFrame.placeX, placeY = newFrame.placeY)
        if (!isFolderOpen || !hasOnlyMapChanged) {
            refresh()
        }
    }

    private fun switchByPlayer() {
        battleSwitch.onPlayerSwitched()
        setFolderOpen(!isFolderOpen)
    }

    private fun setFolderOpen(isOpen: Boolean) {
        isFolderOpen = isOpen
        refresh()
        onFolderToggled(isFolderOpen)
    }

    private fun pick(slot: Int) {
        if (slot != pickedSlot) {
            pickedSlot = slot
            refresh()
        }
    }

    private fun refresh() {
        updateDescription()
        invalidate()
    }

    private fun tap(x: Float, y: Float) {
        val slot = if (isFolderOpen) layout.findSlot(x, y) else null
        when {
            slot != null -> pick(slot)
            layout.isFolderBox(x, y) -> switchByPlayer()
            else -> performClick()
        }
    }

    @SuppressLint("ClickableViewAccessibility") // tap() calls performClick()
    override fun onTouchEvent(event: MotionEvent) = gestures.onTouchEvent(event)

    /** On the map, also changes between the whole one and a closer look that follows the player. */
    override fun performClick(): Boolean {
        if (!isFolderOpen) {
            isZoomed = !isZoomed
            invalidate()
        }
        return super.performClick()
    }

    private fun updateDescription() {
        val description = if (isFolderOpen) describeFolder() else context.getString(R.string.companion_description)
        if (description != contentDescription) {
            contentDescription = description
        }
    }

    private fun describeFolder(): String {
        val folder = frame?.folder
        val slot = folder?.slots?.getOrNull(pickedSlot)
        val chip = if (slot == null) {
            context.getString(R.string.companion_no_chip)
        } else {
            listOfNotNull(
                "${slot.chip.name} ${slot.code}",
                context.getString(R.string.companion_chip_used).takeIf { folder.isUsed(pickedSlot) },
                context.getString(R.string.companion_chip_damage, slot.chip.damage).takeIf { slot.chip.damage.isNotEmpty() },
                slot.chip.description.replace('\n', ' '),
            ).joinToString()
        }
        return context.getString(R.string.companion_folder_description, folder?.chipsLeft ?: 0, GbaCompanionFolder.SIZE, chip)
    }

    override fun onSizeChanged(width: Int, height: Int, oldWidth: Int, oldHeight: Int) {
        super.onSizeChanged(width, height, oldWidth, oldHeight)
        layout = GbaCompanionLayout(width, height)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        drawPanel(canvas, layout.mainPanel)
        if (isFolderOpen) {
            folderPainter.draw(canvas, layout, frame?.folder, pickedSlot)
        } else {
            painter.fill(canvas, layout.map.inset(-layout.px(2f)), GbaCompanionPainter.DARK)
            drawMap(canvas)
        }

        drawPanel(canvas, layout.statsPanel)
        val (hpBox, zennyBox, folderBox) = layout.boxes
        val frame = frame
        drawBox(canvas, hpBox, "HP", frame?.takeIf { it.maxHp > 0 }?.let { "${it.hp}/${it.maxHp}" }, Color.WHITE)
        drawBox(canvas, zennyBox, "Zenny", frame?.takeIf { it.maxHp > 0 }?.zenny?.toString(), GbaCompanionPainter.GREEN)
        if (isFolderOpen) {
            painter.fill(canvas, folderBox.inset(-layout.px(1f)), GbaCompanionPainter.GREEN)
        }
        drawBox(canvas, folderBox, "Folder", frame?.folder?.let { "${it.chipsLeft}/${GbaCompanionFolder.SIZE}" }, Color.WHITE)
    }

    private fun drawPanel(canvas: Canvas, area: GbaCompanionArea) {
        val edge = layout.px(1f)
        painter.fill(canvas, area, GbaCompanionPainter.FRAME, edge, GbaCompanionPainter.FRAME_EDGE)
        painter.fill(canvas, area.inset(layout.px(4f)), GbaCompanionPainter.SLATE, edge, GbaCompanionPainter.FRAME_EDGE)
    }

    private fun drawMap(canvas: Canvas) {
        val frame = frame ?: return
        val map = frame.map ?: return
        val area = layout.map
        val playerX = frame.placeX + SCREEN_WIDTH / 2
        val playerY = frame.placeY + SCREEN_HEIGHT / 2
        val placement = if (isZoomed) {
            GbaCompanionPlacement.zoomed(map.width, map.height, area.width, area.height, playerX, playerY)
        } else {
            GbaCompanionPlacement.whole(map.width, map.height, area.width, area.height)
        }
        val scale = placement.scale
        canvas.withClip(area.left, area.top, area.right, area.bottom) {
            // The map's first tile is an empty one, so its color goes on around the map
            drawColor(map[0, 0])
            withTranslation((area.left + placement.left).toFloat(), (area.top + placement.top).toFloat()) {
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
        val paint = painter.shapePaint
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = layout.unit
        paint.color = Color.WHITE
        canvas.drawRect(frame.placeX * scale, frame.placeY * scale, (frame.placeX + SCREEN_WIDTH) * scale, (frame.placeY + SCREEN_HEIGHT) * scale, paint)
        paint.style = Paint.Style.FILL
    }

    private fun drawMarker(canvas: Canvas, x: Float, y: Float) {
        val paint = painter.shapePaint
        for ((size, color) in listOf(3.5f to GbaCompanionPainter.DARK, 2.5f to GbaCompanionPainter.MARKER)) {
            val reach = size * layout.unit
            paint.color = color
            canvas.drawRect(x - reach, y - reach, x + reach, y + reach, paint)
        }
    }

    /** One value beside its label, or a dash while it isn't known. */
    private fun drawBox(canvas: Canvas, area: GbaCompanionArea, label: String, value: String?, valueColor: Int) {
        val padding = layout.px(BOX_PADDING)
        painter.fill(canvas, area, GbaCompanionPainter.DARK)
        painter.drawText(canvas, label, (area.left + padding).toFloat(), area.centerY, GbaCompanionPainter.LABEL, layout.fontPixel)
        painter.drawText(canvas, value ?: "-", (area.right - padding).toFloat(), area.centerY, valueColor, layout.fontPixel, isAtEnd = true)
    }

    private companion object {
        const val SCREEN_WIDTH = 240
        const val SCREEN_HEIGHT = 160
        const val MAX_FPS = 30f

        // In units
        const val BOX_PADDING = 6f
    }
}
