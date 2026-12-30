package me.magnum.melonds.ui.romlist.ui

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.gestures.rememberScrollableState
import androidx.compose.foundation.gestures.scrollable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.geometry.isSpecified
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.LayoutDirection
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
import me.magnum.melonds.ui.common.crest.sidewaysName
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalCaps
import kotlin.math.abs
import kotlin.math.roundToInt

private val SWIPE_DISTANCE = 48.dp
private val SWIPE_SPEED = 500.dp

/** A game, the title it goes by, and its cover if it has one. */
internal class ShownGame(val rom: Rom, val title: String, val cover: GameCover? = null)

/** A game on show with the way its name has moved, which the picture keeps when another one wipes over it. */
internal class ArtLayer(val game: ShownGame, val scroll: NameScroll = NameScroll()) {
    val key get() = game.rom.focusKey
}

/** The game on show, the one that it wipes over, and how far the wipe is; a wipe that ended leaves nothing under. */
@Stable
internal class ArtWipe(game: ShownGame) {
    var top by mutableStateOf(ArtLayer(game))
        private set
    var under by mutableStateOf<ArtLayer?>(null)
        private set
    val progress = Animatable(1f)

    /** The game at the right edge, which a wipe reaches last. */
    val gameAtRight get() = (under ?: top).game

    /** Wipes to [game]; a change during a wipe takes the place of the game that is coming, so none wait in line and nothing flashes. */
    suspend fun show(game: ShownGame, wipes: Boolean) {
        // A title or cover that arrives leaves the name on its way, and a wipe going
        val sameGame = listOfNotNull(top, under).firstOrNull { it.key == game.rom.focusKey }
        val layer = ArtLayer(game, sameGame?.scroll ?: NameScroll())
        if (wipes && (layer.key != top.key || under != null)) {
            if (under == null) {
                progress.snapTo(0f)
                under = top
            }
            top = layer
            val timeLeft = TerminalMotion.WIPE_MS * (1f - progress.value)
            progress.animateTo(1f, tween(timeLeft.roundToInt(), easing = WipeEasing))
        } else {
            top = layer
            progress.snapTo(1f)
        }
        under = null
    }
}

// The kit's own wipe always starts over, and doesn't tell when it ends
private val WipeEasing = CubicBezierEasing(0.3f, 0.6f, 0.2f, 1f)

/** The large picture of [game], which goes to the next game by a swipe through [onStep] and starts this one by a tap; a new game wipes over the last one, and [onGameAtEnd] tells which one is at the end edge, or null as the picture goes; the names stand still while the library [isCovered]. */
@Composable
internal fun LibraryArt(game: ShownGame, room: ContentRoom, art: GameArtSource, isCovered: () -> Boolean, onGameAtEnd: (ShownGame?) -> Unit, onStep: (Int) -> Unit, onPlay: () -> Unit, onSettings: () -> Unit, modifier: Modifier) {
    val wipes = rememberTerminalMotion().wipes
    val wipe = remember { ArtWipe(game) }
    LaunchedEffect(game, wipes) { wipe.show(game, wipes) }
    val gameAtEnd = if (!wipes) game else if (LocalLayoutDirection.current == LayoutDirection.Ltr) wipe.gameAtRight else wipe.top.game
    SideEffect { onGameAtEnd(gameAtEnd) }
    DisposableEffect(Unit) { onDispose { onGameAtEnd(null) } }
    Box(modifier.artGestures(game.title, onStep, onPlay, onSettings)) {
        wipe.under?.let { under ->
            // Back at the same game, both share its way, which only one may move
            val isStill = { isCovered() || under.scroll === wipe.top.scroll }
            key(under.key) { ArtPicture(under, room, art, isStill, Modifier.fillMaxSize()) }
        }
        val top = if (wipes || wipe.top.game == game) wipe.top else ArtLayer(game)
        Box(Modifier.fillMaxSize().wipedTo { wipe.progress.value }) {
            key(top.key) { ArtPicture(top, room, art, isCovered, Modifier.fillMaxSize()) }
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

/** The picture without its wipe: the moving name and the cover, or the crest, in the game's tint on black, or in black on the light ground; the cover also fills what is behind them, blurred. */
@Composable
private fun ArtPicture(layer: ArtLayer, room: ContentRoom, art: GameArtSource, isCovered: () -> Boolean, modifier: Modifier) {
    val game = layer.game
    val colors = TerminalTheme.colors
    val tint = rememberTint(game.rom, art, colors.dim)
    val backdrop = rememberCoverBackdrop(game.cover)
    Box(modifier.background(colors.ground)) {
        backdrop?.picture?.let { Spacer(Modifier.fillMaxSize().backdrop(it, colors.ground, room.window)) }
        if (room.name > 0.dp) {
            MovingName(
                name = remember(game.title) { sidewaysName(game.title).terminalCaps() },
                letters = room.name - NAME_GAP,
                scroll = layer.scroll,
                isPaused = isCovered,
                color = { if (colors.dark) tint.value else colors.ink },
                modifier = Modifier.padding(start = room.barStart).fillMaxHeight(),
            )
        }
        val area = Modifier
            .fillMaxSize()
            .padding(start = room.coverStart, top = room.padding.calculateTopPadding(), end = room.padding.calculateEndPadding(LocalLayoutDirection.current) + room.sizes.margin)
            .padding(top = if (room.sizes.isWide) 12.dp else 26.dp, bottom = gapUnderCover(room.sizes))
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

/** The room between a cover and the strip. */
internal fun gapUnderCover(sizes: LibrarySizes): Dp = if (sizes.isWide) 13.dp else 26.dp

private const val WASH = 0.45f

/** Draws [picture] toned down toward [ground], so that what lies on it stands out: filling the bounds, or in a [window] that it fills, the part of it where the bounds are, at the window's start or [isAtEnd]. */
internal fun Modifier.backdrop(picture: Painter, ground: Color, window: Size?, isAtEnd: Boolean = false): Modifier = drawBehind {
    val area = window ?: size
    val isAtRight = isAtEnd == (layoutDirection == LayoutDirection.Ltr)
    clipRect {
        translate(left = if (isAtRight) size.width - area.width else 0f) { drawCropped(picture, area) }
        drawRect(ground, alpha = WASH)
    }
}

/** Fills [area] with the middle of [picture], as large as it takes. */
private fun DrawScope.drawCropped(picture: Painter, area: Size) {
    val own = picture.intrinsicSize
    val drawn = if (own.isSpecified && !own.isEmpty()) own * maxOf(area.width / own.width, area.height / own.height) else area
    translate((area.width - drawn.width) / 2, (area.height - drawn.height) / 2) {
        with(picture) { draw(drawn) }
    }
}
