package me.magnum.melonds.ui.emulator.launch

import androidx.compose.animation.core.Animatable
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.wrapContentSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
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
    /** Whether the game runs, and with it the screen's views are its own. */
    var isRunning = false
    val times = LaunchTimes()
}

/** The game whose card shows, on its [tint]. */
internal class GameCard(val rom: Rom, val tint: Color)

// Of the closed card's side, as drawn
private const val CREST_SHARE = 320f / 360f
private val JOLT = 24.dp

/** What [display] shows of the launch [card]: its crest on its tint over the theme's ground, which goes when the halves are in place and close. */
@Composable
internal fun LaunchCard(launch: GameLaunch, card: GameCard, display: LaunchDisplay) = TerminalTheme(launch.dark, launch.style) {
    val ground = TerminalTheme.colors.ground
    val loading = stringResource(R.string.info_loading)
    BoxWithConstraints(
        Modifier
            .fillMaxSize()
            .drawBehind { if (launch.progress.value < LAUNCH_OPEN_END) drawRect(ground) }
            .semantics { contentDescription = loading },
    ) {
        val crest = remember(card) { CrestPattern.of(crestSeed(card.rom)) }
        val crestSide = with(LocalDensity.current) { (launchCardSide(IntSize(constraints.maxWidth, constraints.maxHeight)) * CREST_SHARE).toDp() }
        Layout(
            content = { LaunchPart.entries.forEach { LaunchPartContent(it, launch, crest, crestSide, card.tint) } },
        ) { measurables, constraints ->
            val size = IntSize(constraints.maxWidth, constraints.maxHeight)
            val pieces = launchPieces(launch.progress.value, display, size, launch.areas, JOLT.roundToPx())
            val placeables = pieces.map { measurables[it.part.ordinal].measure(Constraints.fixed(it.rect.width, it.rect.height)) }
            layout(size.width, size.height) {
                placeables.forEachIndexed { index, placeable -> placeable.place(pieces[index].rect.topLeft) }
            }
        }
    }
}

/** A part of the card with its share of the crest at the hinge, which keeps its size while the part grows. */
@Composable
private fun LaunchPartContent(part: LaunchPart, launch: GameLaunch, crest: CrestPattern, crestSide: Dp, tint: Color) {
    val (alignment, offset) = when (part) {
        LaunchPart.WHOLE -> Alignment.Center to 0.dp
        LaunchPart.TOP -> Alignment.BottomCenter to crestSide / 2
        LaunchPart.BOTTOM -> Alignment.TopCenter to -crestSide / 2
    }
    Box(
        Modifier.drawWithContent {
            val closed = size.height / 2 * launchClosedShare(launch.progress.value)
            clipRect(top = closed, bottom = size.height - closed) {
                drawRect(tint)
                this@drawWithContent.drawContent()
            }
        },
    ) {
        Crest(crest, TerminalTheme.colors.onAccent, Modifier.fillMaxSize().wrapContentSize(alignment, unbounded = true).offset(y = offset).size(crestSide))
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
