package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.gestures.rememberScrollableState
import androidx.compose.foundation.gestures.scrollable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.crest.sidewaysWord
import me.magnum.melonds.ui.common.terminal.TerminalReveal
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.bigStyle
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalReveal
import kotlin.math.abs

private val SWIPE_DISTANCE = 48.dp
private val SWIPE_SPEED = 500.dp

/** A game and the title it goes by. */
internal class ShownGame(val rom: Rom, val title: String)

/** Remembers the game that a new one wipes over. */
private class ArtHistory(var now: ShownGame) {
    var before: ShownGame? = null
        private set

    fun update(game: ShownGame) {
        if (game.rom.focusKey != now.rom.focusKey) before = now
        now = game
    }
}

/** The large picture of [game], which goes to the next game by a swipe through [onStep] and starts this one by a tap; a new game wipes over the last one. */
@Composable
internal fun LibraryArt(game: ShownGame, room: ContentRoom, art: GameArtSource, onStep: (Int) -> Unit, onPlay: () -> Unit, onSettings: () -> Unit, modifier: Modifier) {
    val history = remember { ArtHistory(game) }
    history.update(game)
    Box(modifier.artGestures(game.title, onStep, onPlay, onSettings)) {
        val before = history.before
        if (before != null && rememberTerminalMotion().wipes) {
            key(before.rom.focusKey) { ArtPicture(before, room, art, Modifier.fillMaxSize()) }
        }
        // A change in the middle of a wipe starts over with the newest game, so none wait in line
        Box(Modifier.fillMaxSize().terminalReveal(TerminalReveal.WIPE, game.rom.focusKey)) {
            key(game.rom.focusKey) { ArtPicture(game, room, art, Modifier.fillMaxSize()) }
        }
    }
}

@Composable
private fun Modifier.artGestures(title: String, onStep: (Int) -> Unit, onPlay: () -> Unit, onSettings: () -> Unit): Modifier {
    var dragged by remember { mutableFloatStateOf(0f) }
    val density = LocalDensity.current
    return testTag("library_art")
        // With a pull down, nothing here scrolls, so all of it goes to the pull to refresh
        .scrollable(rememberScrollableState { 0f }, Orientation.Vertical)
        .draggable(
            state = rememberDraggableState { dragged += it },
            orientation = Orientation.Horizontal,
            onDragStarted = { dragged = 0f },
            onDragStopped = { speed ->
                val step = with(density) { swipeStep(dragged, speed, SWIPE_DISTANCE.toPx(), SWIPE_SPEED.toPx()) }
                if (step != 0) onStep(step)
            },
            reverseDirection = LocalLayoutDirection.current == LayoutDirection.Rtl,
        )
        // For touch only, as the game's chip has the focus
        .focusProperties { canFocus = false }
        .combinedClickable(
            interactionSource = null,
            indication = null,
            onClickLabel = stringResource(R.string.play),
            role = Role.Button,
            onLongClickLabel = stringResource(R.string.rom_tile_settings),
            onLongClick = onSettings,
            onClick = onPlay,
        )
        .semantics { contentDescription = title }
}

/** How many games a swipe goes on: one to the next for a swipe to the left, one back for one to the right, none for a small one. */
internal fun swipeStep(distance: Float, speed: Float, minDistance: Float, minSpeed: Float): Int {
    val direction = if (abs(speed) >= minSpeed) speed else if (abs(distance) >= minDistance) distance else 0f
    return if (direction < 0f) 1 else if (direction > 0f) -1 else 0
}

// The word's letters and the space before them, as shares of its column
private const val WORD_LETTERS = 0.78f
private const val WORD_START = 0.05f

/** The still picture: the word and the crest in the game's tint on black, or in black on the tint. */
@Composable
private fun ArtPicture(game: ShownGame, room: ContentRoom, art: GameArtSource, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(game.rom, art, if (colors.dark) colors.dim else colors.ground)
    val layoutDirection = LocalLayoutDirection.current
    val startInset = if (layoutDirection == LayoutDirection.Ltr) room.padding.calculateLeftPadding(layoutDirection) else room.padding.calculateRightPadding(layoutDirection)
    val endInset = if (layoutDirection == LayoutDirection.Ltr) room.padding.calculateRightPadding(layoutDirection) else room.padding.calculateLeftPadding(layoutDirection)
    Box(modifier.drawBehind { drawRect(if (colors.dark) colors.ground else tint.value) }) {
        if (room.word > 0.dp) {
            SidewaysWord(
                word = remember(game.title) { sidewaysWord(game.title).terminalCaps() },
                letters = room.word * WORD_LETTERS,
                isOutline = colors.dark,
                color = { if (colors.dark) tint.value else colors.ink },
                modifier = Modifier.padding(start = startInset + room.word * WORD_START).fillMaxHeight(),
            )
        }
        val gap = if (room.sizes.isWide) PaddingValues(top = 20.dp, bottom = 13.dp) else PaddingValues(top = 26.dp, bottom = 26.dp)
        val area = Modifier
            .fillMaxSize()
            .padding(start = startInset + maxOf(room.word, room.sizes.margin), top = room.padding.calculateTopPadding(), end = endInset + room.sizes.margin)
            .padding(gap)
        Box(area, contentAlignment = if (room.sizes.isWide) Alignment.Center else Alignment.TopCenter) {
            GameEmblem(game.rom, game.title, art, if (colors.dark) tint.value else colors.ink, Modifier.aspectRatio(1f))
        }
    }
}

private const val CAPITAL_FONT_PIXELS = 10
// More of a word than any window shows, for a title without spaces
private const val MAX_WORD_LENGTH = 40

/** [word] from the bottom edge up, cut off at the top, with capitals about as wide as [letters]. */
@Composable
private fun SidewaysWord(word: String, letters: Dp, isOutline: Boolean, color: () -> Color, modifier: Modifier) {
    val measurer = rememberTextMeasurer(cacheSize = 1)
    val line = 2.dp
    Spacer(
        modifier.width(letters + line * 2).clipToBounds().drawWithCache {
            val stroke = linePx(line)
            val fontPixel = ((size.width - 2 * stroke) / CAPITAL_FONT_PIXELS).toInt().coerceAtLeast(1)
            val shown = AnnotatedString(word.take(MAX_WORD_LENGTH))
            val layout = measurer.measure(shown, bigStyle(this, fontPixel), softWrap = false, maxLines = 1, layoutDirection = LayoutDirection.Ltr, density = this)
            val style = if (isOutline) Stroke(stroke) else Fill
            onDrawBehind {
                // Turned to the left, the letters' tops point at the start of the column and their baseline is at its end
                translate(left = stroke, top = size.height) {
                    rotate(-90f, pivot = Offset.Zero) {
                        drawText(layout, color(), Offset(0f, CAPITAL_FONT_PIXELS * fontPixel - layout.firstBaseline), drawStyle = style)
                    }
                }
            }
        },
    )
}
