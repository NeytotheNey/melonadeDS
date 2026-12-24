package me.magnum.melonds.ui.emulator.pause

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Spacer
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.asAndroidColorFilter
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.compositeOver
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import me.magnum.melonds.ui.common.component.romlist.BACKDROP_SIZE
import me.magnum.melonds.ui.common.component.romlist.blurredCopy
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalSteps
import kotlin.math.roundToInt

/** A strip of a screen, from [top] to [bottom] of its height, moved [shift] of [SHIFT_WIDTH] to the end. */
private class Strip(val top: Float, val bottom: Float, val shift: Int)

private const val SHIFT_WIDTH = 480f
private val Strips = listOf(
    Strip(0f, 0.18f, -14),
    Strip(0.18f, 0.41f, 22),
    Strip(0.41f, 0.5f, -34),
    Strip(0.5f, 0.72f, 14),
    Strip(0.72f, 0.88f, -25),
    Strip(0.88f, 1f, 8),
)
private val SCREEN_SPACING = 8.dp
private val ShearEasing = terminalSteps(4)

// How far the second ink goes, so PAUSED stays readable over the brightest or darkest part
private const val INK_SHARE = 0.5f

// Wide enough for two screens side by side at about their own shape
private const val SIDE_BY_SIDE_ASPECT = 2.4f

/** The game's [screens] in two inks, cut into strips that slip out of line once; flat strips stand in for a screen without a picture, and [stacked] shows every screen. */
@Composable
internal fun FrozenFrame(screens: List<ImageBitmap?>, stacked: Boolean, modifier: Modifier = Modifier) {
    val colors = TerminalTheme.colors
    val inks = remember(colors) { twoInks(colors) }
    val shears = rememberTerminalMotion().shears
    var slipped by rememberSaveable { mutableStateOf(false) }
    val progress = remember { Animatable(if (slipped || !shears) 1f else 0f) }
    LaunchedEffect(shears) {
        slipped = true
        if (shears) progress.animateTo(1f, tween(TerminalMotion.SHEAR_MS, easing = ShearEasing)) else progress.snapTo(1f)
    }
    Spacer(
        modifier.drawBehind {
            val area = IntSize(size.width.toInt(), size.height.toInt())
            screenBoxes(area, screens.size, stacked, SCREEN_SPACING.roundToPx()).forEachIndexed { index, box ->
                drawStrips(screens[index], box, progress.value, colors.pictureEmpty, inks)
            }
        },
    )
}

/** The first of the game's [screens] that has a picture, small, blurred and in the two inks, for stretching to any size; null without one or while it is made. */
@Composable
internal fun rememberFrozenBackdrop(screens: List<ImageBitmap?>): Painter? {
    val colors = TerminalTheme.colors
    val picture = screens.firstNotNullOfOrNull { it }
    val backdrop by produceState<Painter?>(null, picture, colors) {
        value = picture?.let {
            withContext(Dispatchers.Default) {
                val height = (BACKDROP_SIZE * it.height / it.width).coerceAtLeast(1)
                BitmapPainter(blurredCopy(it.asAndroidBitmap(), BACKDROP_SIZE, height, twoInks(colors).asAndroidColorFilter()).asImageBitmap())
            }
        }
    }
    return backdrop
}

/** Where up to [count] screens go in [area]: under each other when [stacked], else the first one alone or, in a wide area, two side by side. */
internal fun screenBoxes(area: IntSize, count: Int, stacked: Boolean, gap: Int): List<IntRect> {
    val sideBySide = !stacked && area.width >= area.height * SIDE_BY_SIDE_ASPECT
    val shown = if (stacked) count else count.coerceAtMost(if (sideBySide) 2 else 1)
    return List(shown) { index ->
        if (stacked) {
            val height = (area.height - gap * (shown - 1)) / shown
            IntRect(IntOffset(0, index * (height + gap)), IntSize(area.width, height))
        } else {
            val width = (area.width - gap * (shown - 1)) / shown
            IntRect(IntOffset(index * (width + gap), 0), IntSize(width, area.height))
        }
    }.filter { it.width > 0 && it.height > 0 }
}

private fun DrawScope.drawStrips(picture: ImageBitmap?, box: IntRect, progress: Float, empty: Color, inks: ColorFilter) {
    val crop = picture?.let { cropToShape(IntSize(it.width, it.height), box.size) }
    Strips.forEach { strip ->
        val left = box.left + (strip.shift * box.width / SHIFT_WIDTH * progress).roundToInt()
        val top = box.top + (strip.top * box.height).roundToInt()
        val bottom = box.top + (strip.bottom * box.height).roundToInt()
        if (picture == null || crop == null) {
            drawRect(empty, Offset(left.toFloat(), top.toFloat()), Size(box.width.toFloat(), (bottom - top).toFloat()))
        } else {
            clipRect(left.toFloat(), top.toFloat(), (left + box.width).toFloat(), bottom.toFloat()) {
                drawImage(picture, crop.topLeft, crop.size, IntOffset(left, box.top), box.size, colorFilter = inks, filterQuality = FilterQuality.None)
            }
        }
    }
}

/** The middle of [picture] that has the shape of [box]. */
internal fun cropToShape(picture: IntSize, box: IntSize): IntRect {
    val scale = maxOf(box.width / picture.width.toFloat(), box.height / picture.height.toFloat())
    val size = IntSize(
        (box.width / scale).roundToInt().coerceIn(1, picture.width),
        (box.height / scale).roundToInt().coerceIn(1, picture.height),
    )
    return IntRect(IntOffset((picture.width - size.width) / 2, (picture.height - size.height) / 2), size)
}

/** Maps black to white onto ground to accent in the dark theme, and black ink to accent in the light one. */
private fun twoInks(colors: TerminalColors): ColorFilter {
    val black = if (colors.dark) colors.ground else colors.ink.copy(alpha = INK_SHARE).compositeOver(colors.accent)
    val white = if (colors.dark) colors.accent.copy(alpha = INK_SHARE).compositeOver(colors.ground) else colors.accent
    return ColorFilter.colorMatrix(
        ColorMatrix(
            floatArrayOf(
                white.red - black.red, 0f, 0f, 0f, black.red * 255f,
                0f, white.green - black.green, 0f, 0f, black.green * 255f,
                0f, 0f, white.blue - black.blue, 0f, black.blue * 255f,
                0f, 0f, 0f, 1f, 0f,
            ),
        ),
    )
}
