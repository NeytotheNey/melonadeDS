package me.magnum.melonds.ui.romlist.ui

import android.graphics.Paint
import android.graphics.Rect
import android.graphics.Typeface
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.gestures.rememberScrollableState
import androidx.compose.foundation.gestures.scrollable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Fill
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFontFamilyResolver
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
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import coil.size.Scale
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.GameCover
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.component.romlist.FramedCover
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.coverRatio
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.rememberCover
import me.magnum.melonds.ui.common.component.romlist.rememberCoverBackdrop
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.crest.sidewaysWord
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.bigStyle
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalBigFontPx
import me.magnum.melonds.ui.common.terminal.terminalCaps
import java.text.BreakIterator
import java.text.Normalizer
import kotlin.math.abs
import kotlin.math.roundToInt

private val SWIPE_DISTANCE = 48.dp
private val SWIPE_SPEED = 500.dp

/** A game, the title it goes by, and its cover if it has one. */
internal class ShownGame(val rom: Rom, val title: String, val cover: GameCover? = null)

/** The game on show, the one that it wipes over, and how far the wipe is; a wipe that ended leaves nothing under. */
@Stable
private class ArtWipe(game: ShownGame) {
    var top by mutableStateOf(game)
        private set
    var under by mutableStateOf<ShownGame?>(null)
        private set
    val progress = Animatable(1f)

    /** Wipes to [game]; a change during a wipe takes the place of the game that is coming, so none wait in line and nothing flashes. */
    suspend fun show(game: ShownGame, wipes: Boolean) {
        // A title or cover that arrives during a wipe leaves it going
        if (wipes && (game.rom.focusKey != top.rom.focusKey || under != null)) {
            if (under == null) {
                progress.snapTo(0f)
                under = top
            }
            top = game
            val timeLeft = TerminalMotion.WIPE_MS * (1f - progress.value)
            progress.animateTo(1f, tween(timeLeft.roundToInt(), easing = WipeEasing))
        } else {
            top = game
            progress.snapTo(1f)
        }
        under = null
    }
}

// The kit's own wipe always starts over, and doesn't tell when it ends
private val WipeEasing = CubicBezierEasing(0.3f, 0.6f, 0.2f, 1f)

/** The large picture of [game], which goes to the next game by a swipe through [onStep] and starts this one by a tap; a new game wipes over the last one. */
@Composable
internal fun LibraryArt(game: ShownGame, room: ContentRoom, art: GameArtSource, onStep: (Int) -> Unit, onPlay: () -> Unit, onSettings: () -> Unit, modifier: Modifier) {
    val wipes = rememberTerminalMotion().wipes
    val wipe = remember { ArtWipe(game) }
    LaunchedEffect(game, wipes) { wipe.show(game, wipes) }
    Box(modifier.artGestures(game.title, onStep, onPlay, onSettings)) {
        wipe.under?.let { under ->
            key(under.rom.focusKey) { ArtPicture(under, room, art, Modifier.fillMaxSize()) }
        }
        val top = if (wipes) wipe.top else game
        Box(Modifier.fillMaxSize().wipedTo { wipe.progress.value }) {
            key(top.rom.focusKey) { ArtPicture(top, room, art, Modifier.fillMaxSize()) }
        }
    }
}

/** Shows the first [part] of the width, from the left. */
private fun Modifier.wipedTo(part: () -> Float): Modifier = drawWithContent {
    val shown = part()
    if (shown >= 1f) drawContent() else clipRect(right = size.width * shown) { this@drawWithContent.drawContent() }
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

/** The still picture: the word and the cover, or the crest, in the game's tint on black, or in black on the light ground; the cover also fills what is behind them, blurred. */
@Composable
private fun ArtPicture(game: ShownGame, room: ContentRoom, art: GameArtSource, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(game.rom, art, colors.dim)
    val layoutDirection = LocalLayoutDirection.current
    val startInset = if (layoutDirection == LayoutDirection.Ltr) room.padding.calculateLeftPadding(layoutDirection) else room.padding.calculateRightPadding(layoutDirection)
    val endInset = if (layoutDirection == LayoutDirection.Ltr) room.padding.calculateRightPadding(layoutDirection) else room.padding.calculateLeftPadding(layoutDirection)
    val backdrop = rememberCoverBackdrop(game.cover)
    Box(modifier.background(colors.ground)) {
        backdrop?.picture?.let { Image(it, contentDescription = null, Modifier.fillMaxSize().washed(colors.ground), contentScale = ContentScale.Crop) }
        if (room.word > 0.dp) {
            SidewaysWord(
                word = remember(game.title) { sidewaysWord(game.title).terminalCaps() },
                letters = room.word * WORD_LETTERS,
                isOutline = colors.dark,
                color = { if (colors.dark) tint.value else colors.ink },
                modifier = Modifier.padding(start = startInset + room.word * WORD_START).fillMaxHeight(),
            )
        }
        val gap = if (room.sizes.isWide) PaddingValues(top = 12.dp, bottom = 13.dp) else PaddingValues(top = 26.dp, bottom = 26.dp)
        val area = Modifier
            .fillMaxSize()
            .padding(start = startInset + maxOf(room.word, room.sizes.margin), top = room.padding.calculateTopPadding(), end = endInset + room.sizes.margin)
            .padding(gap)
        BoxWithConstraints(area, contentAlignment = if (room.sizes.isWide) Alignment.Center else Alignment.TopCenter) {
            val picture = rememberCover(game.cover, DpSize(maxWidth, maxHeight), Scale.FIT)
            val ink = if (colors.dark) tint.value else colors.ink
            // Not before its backdrop, which would pop in behind it
            if (picture != null && backdrop != null) {
                FramedCover(picture, ink, borderWidth = 2.dp, Modifier.aspectRatio(picture.coverRatio()))
            } else {
                GameEmblem(game.rom, game.title, art, ink, Modifier.aspectRatio(1f))
            }
        }
    }
}

private const val WASH = 0.45f

/** Tones the content down toward [ground], so that the word and the controls stand out from it. */
private fun Modifier.washed(ground: Color): Modifier = drawWithContent {
    drawContent()
    drawRect(ground, alpha = WASH)
}

private const val CAPITAL_FONT_PIXELS = 10
// More of a word than any window shows, for a title without spaces
private const val MAX_WORD_LENGTH = 40
// Room past the baseline for a tail, as a Q has
private const val TAIL_SHARE = 0.12f
private val MARKS = Regex("\\p{M}+")

/** The text size of a word, and how far its baseline is from where its letters' tops may reach. */
internal data class WordFit(val fontPx: Float, val baseline: Float, val isPixelFont: Boolean)

/** Fits a word into a column [room] px wide, going by the ink above and below the baseline at 1 px of text size: capitals of the pixel font get whole font pixels, and another font's letters all of the room. */
internal fun fitWord(room: Float, inkTop: Float, inkBottom: Float): WordFit {
    val pixelCapitals = CAPITAL_FONT_PIXELS / terminalBigFontPx(1)
    if (inkTop + inkBottom <= pixelCapitals * (1 + 2 * TAIL_SHARE)) {
        val fontPixel = (room / CAPITAL_FONT_PIXELS).toInt().coerceAtLeast(1)
        return WordFit(terminalBigFontPx(fontPixel), (CAPITAL_FONT_PIXELS * fontPixel).toFloat(), isPixelFont = true)
    }
    val fontPx = room / (inkTop + inkBottom)
    return WordFit(fontPx, inkTop * fontPx, isPixelFont = false)
}

/** How many of [count] characters fit whole into [room], where [widthOf] is the width of the first ones alone, which grows in either writing direction; at least one, so that something shows. */
internal fun wholeCharacters(count: Int, room: Float, widthOf: (Int) -> Float): Int = (2..count).takeWhile { widthOf(it) <= room }.lastOrNull() ?: 1

/** The offsets in [text] where a character ends, with its marks and both halves of a surrogate pair. */
private fun characterEnds(text: String): List<Int> {
    val breaks = BreakIterator.getCharacterInstance().apply { setText(text) }
    return generateSequence { breaks.next().takeIf { it != BreakIterator.DONE } }.toList()
}

/** [word] from the bottom edge up, cut off at the top, in another font after a whole character, with letters about as tall as [letters] is wide. */
@Composable
private fun SidewaysWord(word: String, letters: Dp, isOutline: Boolean, color: () -> Color, modifier: Modifier) {
    val measurer = rememberTextMeasurer(cacheSize = 1)
    val density = LocalDensity.current
    val style = remember(density) { bigStyle(density, 1) }
    val typeface by LocalFontFamilyResolver.current.resolve(style.fontFamily)
    val line = 2.dp
    Spacer(
        modifier.width(letters * (1 + TAIL_SHARE) + line * 2).clipToBounds().drawWithCache {
            val stroke = linePx(line)
            val shown = word.take(MAX_WORD_LENGTH)
            val fit = wordInk(shown, typeface as? Typeface).let { fitWord(letters.toPx(), -it.top.toFloat() / INK_TEXT_PX, it.bottom.toFloat() / INK_TEXT_PX) }
            val wordStyle = style.copy(fontSize = fit.fontPx.toSp(), lineHeight = TextUnit.Unspecified)
            fun measured(text: String) = measurer.measure(AnnotatedString(text), wordStyle, softWrap = false, maxLines = 1, layoutDirection = LayoutDirection.Ltr, density = this)
            var layout = measured(shown)
            if (!fit.isPixelFont && layout.size.width > size.height) {
                // Half of a full-width character reads as another one, while the pixel letters stay readable
                val ends = characterEnds(shown)
                fun first(count: Int) = measured(shown.take(ends[count - 1]))
                layout = first(wholeCharacters(ends.size, size.height - stroke) { first(it).size.width.toFloat() })
            }
            val drawStyle = if (isOutline) Stroke(stroke) else Fill
            onDrawBehind {
                // Turned to the left, the letters' tops point at the start of the column and their baseline is at its end
                translate(left = stroke, top = size.height) {
                    rotate(-90f, pivot = Offset.Zero) {
                        drawText(layout, color(), Offset(0f, fit.baseline - layout.firstBaseline), drawStyle = drawStyle)
                    }
                }
            }
        },
    )
}

private const val INK_TEXT_PX = 200f

/** The bounds of what [word] draws at [INK_TEXT_PX], in the fonts Android takes for letters that [typeface] lacks; accents don't count, or they would shrink the word. */
private fun wordInk(word: String, typeface: Typeface?): Rect {
    val letters = Normalizer.normalize(word, Normalizer.Form.NFD).replace(MARKS, "")
    val paint = Paint().apply {
        textSize = INK_TEXT_PX
        this.typeface = typeface
    }
    return Rect().also { paint.getTextBounds(letters, 0, letters.length, it) }
}
