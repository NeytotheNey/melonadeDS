package me.magnum.melonds.ui.common.view

import android.content.Context
import android.graphics.Matrix
import android.graphics.Path
import android.graphics.RectF
import androidx.annotation.DrawableRes
import androidx.core.content.ContextCompat
import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.input.ControllerStyle

/** Builders for the raised on-screen buttons, whose shapes must match the input handlers' hit areas. */
object RaisedButtons {
    private const val OFF_ICON_ALPHA = 90

    /** Lip depth and pressed travel in design units, for one design size. */
    private class Depth(val lip: Float, val travel: Float)

    // D-pad and ABXY, on the 512 grid
    private val PAD_DEPTH = Depth(20f, 16f)
    // L and R, on the 128 grid
    private val SHOULDER_DEPTH = Depth(10f, 8f)
    // Start, Select and the icon buttons, on the 64 grid
    private val SMALL_DEPTH = Depth(7f, 5.6f)

    /** How far the D-pad, ABXY and A/B buttons move out at spacing 1, in design units; the box grows by twice this. */
    const val SPACING_EXTRA = 128f

    /** Design box size of the D-pad, ABXY and A/B at [spacing], 512 at 0 to 768 at 1; the view must grow by the same ratio. */
    fun spacedDesignSize(spacing: Float): Float {
        return 512f + 2f * SPACING_EXTRA * spacing
    }

    fun dpad(context: Context, style: ControllerStyle, spacing: Float = 0f): RaisedButtonView {
        return build(context, style, spacedDesignSize(spacing), PAD_DEPTH, dpadParts(spacing))
    }

    /** The parts of [dpad] at [spacing] (0 to 1), drawn in a [spacedDesignSize] box. */
    fun dpadParts(spacing: Float): List<RaisedButtonView.Part> {
        // The center square is 10 units above the middle so that the cross plus its lip is centered in the box
        val extra = SPACING_EXTRA * spacing
        val cx = spacedDesignSize(spacing) / 2f
        val cy = cx - 10f
        val halfWidth = 80f
        val armStart = halfWidth + 6f + extra
        val reach = 232f + extra
        // Glyphs sit halfway along their arm
        val glyphOffset = (armStart + reach) / 2f
        val corner = 16f
        fun arm(shape: Path, input: Input, glyph: Path, pixelIcon: PixelIcon): RaisedButtonView.Part {
            return RaisedButtonView.Part(shape, input, glyph = glyph, isDpad = true, pixelIcon = pixelIcon)
        }
        return listOf(
            RaisedButtonView.Part(roundRect(cx - halfWidth, cy - halfWidth, cx + halfWidth, cy + halfWidth, corner), pressable = false, isDpad = true),
            arm(roundRect(cx - halfWidth, cy - reach, cx + halfWidth, cy - armStart, corner), Input.UP, triangle(cx, cy - glyphOffset, 0f, -1f), PixelIcons.ARROW_UP),
            arm(roundRect(cx - halfWidth, cy + armStart, cx + halfWidth, cy + reach, corner), Input.DOWN, triangle(cx, cy + glyphOffset, 0f, 1f), PixelIcons.ARROW_DOWN),
            arm(roundRect(cx - reach, cy - halfWidth, cx - armStart, cy + halfWidth, corner), Input.LEFT, triangle(cx - glyphOffset, cy, -1f, 0f), PixelIcons.ARROW_LEFT),
            arm(roundRect(cx + armStart, cy - halfWidth, cx + reach, cy + halfWidth, corner), Input.RIGHT, triangle(cx + glyphOffset, cy, 1f, 0f), PixelIcons.ARROW_RIGHT),
        )
    }

    fun abxy(context: Context, style: ControllerStyle, spacing: Float = 0f, swapped: Boolean = false): RaisedButtonView {
        return build(context, style, spacedDesignSize(spacing), PAD_DEPTH, abxyParts(spacing, swapped))
    }

    /** The parts of [abxy] at [spacing] (0 to 1), drawn in a [spacedDesignSize] box; the inputs are where [ButtonsInputHandler][me.magnum.melonds.ui.emulator.input.ButtonsInputHandler] has them. */
    fun abxyParts(spacing: Float, swapped: Boolean): List<RaisedButtonView.Part> {
        // The middle sits 2 units above the center of the box, which leaves room for the lip under the bottom button
        val cx = spacedDesignSize(spacing) / 2f
        val cy = cx - 2f
        val offset = 160f + SPACING_EXTRA * spacing
        return listOf(
            faceButton(cx, cy - offset, 78f, if (swapped) Input.Y else Input.X, 64f),
            faceButton(cx - offset, cy, 78f, if (swapped) Input.X else Input.Y, 64f),
            faceButton(cx + offset, cy, 78f, if (swapped) Input.B else Input.A, 64f),
            faceButton(cx, cy + offset, 78f, if (swapped) Input.A else Input.B, 64f),
        )
    }

    fun ab(context: Context, style: ControllerStyle, spacing: Float = 0f, swapped: Boolean = false): RaisedButtonView {
        return build(context, style, spacedDesignSize(spacing), PAD_DEPTH, abParts(spacing, swapped))
    }

    /** The GBA's B low left and A high right in a [spacedDesignSize] box, or the other way around with [swapped]; [AbButtonsInputHandler][me.magnum.melonds.ui.emulator.input.AbButtonsInputHandler] uses the same centers. */
    fun abParts(spacing: Float, swapped: Boolean): List<RaisedButtonView.Part> {
        return listOf(
            faceButton(AB_LEFT_CENTER_X, abLeftCenterY(spacing), AB_RADIUS, if (swapped) Input.A else Input.B, 80f),
            faceButton(abRightCenterX(spacing), AB_RIGHT_CENTER_Y, AB_RADIUS, if (swapped) Input.B else Input.A, 80f),
        )
    }

    /** The right button keeps its distance to the top right corner as [spacing] grows the box. */
    fun abRightCenterX(spacing: Float): Float {
        return 352f + spacedDesignSize(spacing) - 512f
    }

    /** The left button keeps its distance to the bottom left corner as [spacing] grows the box. */
    fun abLeftCenterY(spacing: Float): Float {
        return 320f + spacedDesignSize(spacing) - 512f
    }

    const val AB_RADIUS = 100f
    const val AB_LEFT_CENTER_X = 160f
    const val AB_RIGHT_CENTER_Y = 184f

    fun shoulderL(context: Context, style: ControllerStyle): RaisedButtonView {
        return build(context, style, 128f, SHOULDER_DEPTH, listOf(RaisedButtonView.Part(shoulderShape(false), label = "L", labelX = 40f, labelY = 59f, labelSize = 60f)))
    }

    fun shoulderR(context: Context, style: ControllerStyle): RaisedButtonView {
        return build(context, style, 128f, SHOULDER_DEPTH, listOf(RaisedButtonView.Part(shoulderShape(true), label = "R", labelX = 88f, labelY = 59f, labelSize = 60f)))
    }

    fun start(context: Context, style: ControllerStyle): RaisedButtonView {
        return build(context, style, 64f, SMALL_DEPTH, listOf(circleButton(32f, 28.5f, 28f, null, "START", 12f)))
    }

    fun select(context: Context, style: ControllerStyle): RaisedButtonView {
        return build(context, style, 64f, SMALL_DEPTH, listOf(circleButton(32f, 28.5f, 28f, null, "SELECT", 12f)))
    }

    /** Rounded square with [iconRes]; [offIconRes], or a dimmed icon with [dimWhenOff], shows while toggled off. */
    fun iconButton(context: Context, style: ControllerStyle, @DrawableRes iconRes: Int?, @DrawableRes offIconRes: Int? = null, dimWhenOff: Boolean = false): RaisedButtonView {
        val icon = iconRes?.let { ContextCompat.getDrawable(context, it)?.mutate() }
        val offIcon = when {
            offIconRes != null -> ContextCompat.getDrawable(context, offIconRes)?.mutate()
            dimWhenOff && iconRes != null -> ContextCompat.getDrawable(context, iconRes)?.mutate()?.apply { alpha = OFF_ICON_ALPHA }
            else -> null
        }
        // Pixel styles draw hand-drawn icons instead, and a dimmed off icon dims the normal one
        val pixelIcon = iconRes?.let { PixelIcons.forDrawable(it) }
        val pixelOffIcon = offIconRes?.let { PixelIcons.forDrawable(it) }
        // Same proportions as Start/Select: the 57 unit face plus its 7 unit lip fill the 64 unit square
        val shape = roundRect(3.5f, 0f, 60.5f, 57f, 11.4f)
        val part = RaisedButtonView.Part(shape, icon = icon, offIcon = offIcon, pixelIcon = pixelIcon, pixelOffIcon = pixelOffIcon)
        return build(context, style, 64f, SMALL_DEPTH, listOf(part))
    }

    private fun build(context: Context, style: ControllerStyle, designSize: Float, depth: Depth, parts: List<RaisedButtonView.Part>): RaisedButtonView {
        return RaisedButtonView(context, designSize, depth.lip, depth.travel, parts, ControllerAppearance.of(style))
    }

    private fun faceButton(cx: Float, cy: Float, radius: Float, input: Input, labelSize: Float): RaisedButtonView.Part {
        return circleButton(cx, cy, radius, input, input.name, labelSize)
    }

    private fun circleButton(cx: Float, cy: Float, radius: Float, input: Input?, label: String, labelSize: Float): RaisedButtonView.Part {
        val shape = Path().apply { addCircle(cx, cy, radius, Path.Direction.CW) }
        return RaisedButtonView.Part(shape, input, label = label, labelX = cx, labelY = cy, labelSize = labelSize)
    }

    private fun roundRect(left: Float, top: Float, right: Float, bottom: Float, radius: Float): Path {
        return Path().apply { addRoundRect(RectF(left, top, right, bottom), radius, radius, Path.Direction.CW) }
    }

    private fun triangle(cx: Float, cy: Float, dx: Float, dy: Float): Path {
        val halfLength = 20f
        val halfWidth = 26f
        return Path().apply {
            moveTo(cx + dx * halfLength, cy + dy * halfLength)
            lineTo(cx - dx * halfLength - dy * halfWidth, cy - dy * halfLength + dx * halfWidth)
            lineTo(cx - dx * halfLength + dy * halfWidth, cy - dy * halfLength - dx * halfWidth)
            close()
        }
    }

    // L-shaped tab in a 128 grid, a full-width bar with a stem down the outer side, ending at 118 to leave room for the lip
    private fun shoulderShape(mirrored: Boolean): Path {
        val bar = Path().apply {
            addRoundRect(RectF(0f, 0f, 128f, 70f), floatArrayOf(12f, 12f, 12f, 12f, 8f, 8f, 8f, 8f), Path.Direction.CW)
        }
        val stem = Path().apply {
            addRoundRect(RectF(0f, 0f, 80f, 118f), floatArrayOf(12f, 12f, 0f, 0f, 8f, 8f, 12f, 12f), Path.Direction.CW)
        }
        bar.op(stem, Path.Op.UNION)
        if (mirrored) {
            bar.transform(Matrix().apply { setScale(-1f, 1f, 64f, 0f) })
        }
        return bar
    }
}
