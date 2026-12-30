package me.magnum.melonds.ui.romlist.ui

import android.os.SystemClock
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.nestedscroll.NestedScrollConnection
import androidx.compose.ui.input.nestedscroll.NestedScrollSource
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.drop
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalBox
import kotlin.math.abs

/** How far the games scroll by touch in a second before the letter pops up. */
private val FAST_SCROLL = 1500.dp
private const val STAY_MS = 500L
private const val FADE_MS = 120
private val POPUP_SIZE = 68.dp
private val POPUP_LETTER = 48.dp

// Long enough to even out the frames, and the longest that a finger or a fling goes without a move
private const val SPEED_WINDOW_MS = 80L
private const val SPEED_PAUSE_MS = 100L

/** Whether a scroll goes faster than [limit] px in a second, by how far it got in the last short while. */
internal class ScrollSpeed(private val limit: Float) {
    private var start = 0L
    private var last = 0L
    private var distance = 0f
    private var isFast = false

    /** Takes a move by [delta] px at [now] ms. */
    fun isFastAfter(delta: Float, now: Long): Boolean {
        if (now - last > SPEED_PAUSE_MS) {
            // How long this first move took isn't known
            start = now
            distance = 0f
            isFast = false
        } else {
            distance += delta
        }
        last = now
        val time = now - start
        if (time >= SPEED_WINDOW_MS) {
            isFast = abs(distance) * 1000 / time > limit
            start = now
            distance = 0f
        }
        return isFast
    }
}

/** Carries every fast move of the games to the popup. */
internal class LetterPopup {
    val moves = MutableSharedFlow<GameScroller?>(extraBufferCapacity = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)

    /** Shows the letter of the first whole game in [scroller], or of the shown game without one, for a moment after the last call. */
    fun show(scroller: GameScroller?) {
        moves.tryEmit(scroller)
    }
}

/** Calls [onFastScroll] for each move while the games in [scroller] go fast by a drag or a fling. */
@Composable
internal fun Modifier.tellsFastScroll(scroller: GameScroller, onFastScroll: (GameScroller) -> Unit): Modifier {
    val limit = with(LocalDensity.current) { FAST_SCROLL.toPx() }
    val currentOnFastScroll by rememberUpdatedState(onFastScroll)
    return nestedScroll(
        remember(scroller, limit) {
            object : NestedScrollConnection {
                private val speed = ScrollSpeed(limit)

                override fun onPostScroll(consumed: Offset, available: Offset, source: NestedScrollSource): Offset {
                    // The games scroll one way only, so the other part is 0
                    if (speed.isFastAfter(consumed.x + consumed.y, SystemClock.uptimeMillis())) currentOnFastScroll(scroller)
                    return Offset.Zero
                }
            }
        },
    )
}

/** The first game that is whole in sight. */
private fun GamesLayout.firstWhole(): Int = (games.firstOrNull { it.offset >= start && it.offset + it.size <= end } ?: games.firstOrNull())?.index ?: -1

/** A box with the current letter while the games go by fast, only to look at: by touch as [popup] tells, and by keys as the [selectedGame] changes while a direction is held. */
@Composable
internal fun LetterPopupBox(popup: LetterPopup, letters: LibraryLetters, selectedGame: () -> String?, isDirectionHeld: () -> Boolean) {
    var isShown by remember { mutableStateOf(false) }
    var scroller by remember { mutableStateOf<GameScroller?>(null) }
    LaunchedEffect(popup) {
        popup.moves.collectLatest {
            scroller = it
            isShown = true
            delay(STAY_MS)
            isShown = false
        }
    }
    LaunchedEffect(popup, selectedGame) {
        snapshotFlow(selectedGame).drop(1).collect { if (isDirectionHeld()) popup.show(null) }
    }
    val fades = rememberTerminalMotion().wipes
    val alpha = animateFloatAsState(if (isShown) 1f else 0f, if (fades) tween(FADE_MS) else snap(), label = "letter")
    val isGone by remember { derivedStateOf { alpha.value == 0f } }
    if (isGone && !isShown) return
    // Read here only, so that a scroll recomposes nothing until the letter is another
    val letter by remember(letters) { derivedStateOf { scroller?.let { letters.at(it.layout().firstWhole()) } ?: letters.shown() } }
    val colors = TerminalTheme.colors
    Box(
        Modifier.graphicsLayer { this.alpha = alpha.value }.clearAndSetSemantics { }.size(POPUP_SIZE).terminalBox(colors.ground, border = colors.segmentLine),
        contentAlignment = Alignment.Center,
    ) {
        letter?.let { TerminalBigText(it.toString(), POPUP_LETTER, color = colors.rowTitle) }
    }
}
