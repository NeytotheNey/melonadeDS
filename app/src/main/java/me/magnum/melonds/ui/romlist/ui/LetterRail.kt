package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.layout.Spacer
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import kotlin.math.roundToInt

private val LETTER_SIZE = 10.dp
private val MIN_LETTER_STEP = 9.dp
private val MAX_LETTER_STEP = 16.dp
private val SHADOW_BLUR = 3.dp

// One shadow of such thin letters is too faint on a pale cover
private const val SHADOW_PASSES = 4

/** The letters of the open tab's games in their order, that of the shown game, and that of the game at a place. */
internal class LibraryLetters(val all: List<Char>, val shown: () -> Char?, val at: (Int) -> Char?)

/** The room for each of [count] letters along [length], or null where they don't all fit or there is nothing to tell apart. */
internal fun letterStep(count: Int, length: Dp): Dp? {
    return if (count < 2 || MIN_LETTER_STEP * count > length) null else minOf(length / count, MAX_LETTER_STEP)
}

/** Small [letters] in the middle of the bounds with the shown game's lit, only to look at; [isOverPicture] sets them off from what is behind. */
@Composable
internal fun LetterRail(letters: LibraryLetters, orientation: Orientation, isOverPicture: Boolean, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val style = TerminalTheme.typography.mono12
    val measurer = rememberTextMeasurer()
    Spacer(
        modifier.drawWithCache {
            val isVertical = orientation == Orientation.Vertical
            val length = if (isVertical) size.height else size.width
            val step = letterStep(letters.all.size, length.toDp())?.toPx() ?: return@drawWithCache onDrawBehind { }
            val shadow = if (isOverPicture) Shadow(colors.ground, blurRadius = SHADOW_BLUR.toPx()) else null
            // From dp, so the font scale doesn't reach it
            val lines = letters.all.map { measurer.measure(it.toString(), style.copy(fontSize = LETTER_SIZE.toSp(), shadow = shadow)) }
            val start = (length - step * lines.size) / 2
            onDrawBehind {
                val shown = letters.shown()
                lines.forEachIndexed { index, line ->
                    val along = start + step * (index + 0.5f)
                    val center = when {
                        isVertical -> Offset(size.width / 2, along)
                        layoutDirection == LayoutDirection.Rtl -> Offset(size.width - along, size.height / 2)
                        else -> Offset(along, size.height / 2)
                    }
                    val place = Offset((center.x - line.size.width / 2f).roundToInt().toFloat(), (center.y - line.size.height / 2f).roundToInt().toFloat())
                    val color = if (letters.all[index] == shown) colors.rowTitle else colors.dim
                    repeat(if (isOverPicture) SHADOW_PASSES else 1) { drawText(line, color, place) }
                }
            }
        },
    )
}
