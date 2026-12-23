package me.magnum.melonds.ui.emulator.launch

import androidx.compose.animation.core.Animatable
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.ContentDrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.layout.layout
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.delay
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.ui.common.crest.Crest
import me.magnum.melonds.ui.common.crest.CrestPattern
import me.magnum.melonds.ui.common.crest.crestSeed
import me.magnum.melonds.ui.common.crest.rememberGameTint
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced

/** One start of a game or the firmware, for as long as something covers its loading; [card] is null for the plain screen. */
internal class GameLaunch(val card: GameCard?, val style: TerminalStyle, val dark: Boolean, val textDelayMillis: Long) {
    /** Of the card's whole way, from 0 to 1. */
    val progress = Animatable(0f)
    var areas by mutableStateOf(emptyList<LaunchArea>())
    /** True with the game's first frame, false when it is not waited for any more. */
    val firstFrame = CompletableDeferred<Boolean>()
    /** Whether the game runs; stays true after its first frame. */
    var isRunning = false
    val times = LaunchTimes()
}

/** The game whose card shows, on its tint: from memory if it is there, else as soon as it is loaded. */
internal class GameCard(val rom: Rom, val cachedTint: (Rom) -> Int?, val loadTint: suspend (Rom) -> Int)

private val JOLT = 24.dp

/** What [display] shows of the launch [card]: its crest on its tint over the theme's ground, which goes when the halves are in place and close. */
@Composable
internal fun LaunchCard(launch: GameLaunch, card: GameCard, display: LaunchDisplay) = TerminalTheme(launch.dark, launch.style) {
    val ground = TerminalTheme.colors.ground
    val loading = stringResource(R.string.info_loading)
    val tint = rememberGameTint(card.rom, card.cachedTint, card.loadTint, TerminalTheme.colors.dim)
    Box(
        Modifier
            .fillMaxSize()
            .semantics { contentDescription = loading }
            .drawWithCache {
                val shownSize = IntSize(size.width.toInt(), size.height.toInt())
                val jolt = JOLT.roundToPx()
                // Derived, so a display whose part stands still or waits is not drawn again: the game loads meanwhile
                val hasGround by derivedStateOf { launch.progress.value < LAUNCH_OPEN_END }
                val pieces by derivedStateOf { launchPieces(launch.progress.value, display, shownSize, launch.areas, jolt) }
                val closedShare by derivedStateOf { launchClosedShare(launch.progress.value) }
                onDrawWithContent {
                    if (hasGround) drawRect(ground)
                    pieces.forEach { drawPiece(it, closedShare, launchCrestSide(shownSize), tint.value) }
                }
            },
    ) {
        val crest = remember(card) { CrestPattern.of(crestSeed(card.rom)) }
        // Laid out once at the corner, as each piece moves it where it needs it while it draws
        Crest(crest, TerminalTheme.colors.onAccent, Modifier.layout { measurable, constraints ->
            val side = launchCrestSide(IntSize(constraints.maxWidth, constraints.maxHeight))
            val placeable = measurable.measure(Constraints.fixed(side, side))
            layout(constraints.maxWidth, constraints.maxHeight) { placeable.place(0, 0) }
        })
    }
}

/** Draws [piece] on [tint], with its share of the crest, which is the content and keeps its size while the piece grows. */
private fun ContentDrawScope.drawPiece(piece: LaunchPiece, closedShare: Float, crestSide: Int, tint: Color) {
    val rect = piece.rect
    val closed = rect.height / 2f * closedShare
    val crest = launchCrestOffset(piece, crestSide)
    clipRect(rect.left.toFloat(), rect.top + closed, rect.right.toFloat(), rect.bottom - closed) {
        drawRect(tint)
        translate(crest.x.toFloat(), crest.y.toFloat()) { this@drawPiece.drawContent() }
    }
}

/** The plain screen while something loads: the theme's ground and a word. */
@Composable
internal fun LoadingScreen(launch: GameLaunch) = TerminalTheme(launch.dark, launch.style) {
    var showsText by remember { mutableStateOf(launch.textDelayMillis == 0L) }
    LaunchedEffect(launch) {
        delay(launch.textDelayMillis)
        showsText = true
    }
    Box(Modifier.fillMaxSize().background(TerminalTheme.colors.ground), contentAlignment = Alignment.Center) {
        if (showsText) TerminalText(stringResource(R.string.info_loading), style = TerminalTheme.typography.mono16.spaced(), color = TerminalTheme.colors.dim)
    }
}
