package me.magnum.melonds.ui.settings

import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.crest.Crest
import me.magnum.melonds.ui.common.crest.CrestPattern
import me.magnum.melonds.ui.common.terminal.ResumeButton
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalCutShape
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import java.util.Locale

// Stands in for the color a game gets from its icon
private val PreviewTint = Color(0xFFFF9D2E)
private const val PREVIEW_CREST_SEED = "AMTE"
private val CardGap = 10.dp
private val TitleGap = 16.dp
private val MinCrest = 64.dp

/** The look as the Appearance page sets it, beside the page: a game's card over the RESUME block. */
@Composable
internal fun AppearancePreviewColumn() {
    Preview {
        Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(CardGap)) {
            GameCard(Modifier.fillMaxWidth().weight(1f), artSize = 240.dp, titleSize = 48.dp)
            ResumeBlock(Modifier.height(104.dp), textSize = 74.dp, cut = 26.dp)
        }
    }
}

/** The same over the page in a narrow window, with the RESUME block only if there is room for it. */
@Composable
internal fun AppearancePreviewCard(hasResume: Boolean) {
    Preview {
        Column(Modifier.padding(bottom = 12.dp), verticalArrangement = Arrangement.spacedBy(CardGap)) {
            GameCard(Modifier.fillMaxWidth().height(270.dp), artSize = 160.dp, titleSize = 42.dp)
            if (hasResume) ResumeBlock(Modifier.height(72.dp), textSize = 56.dp, cut = 20.dp)
        }
    }
}

// The layer on top takes the touches, so the RESUME block does not answer to them
@Composable
private fun Preview(content: @Composable () -> Unit) {
    Box {
        content()
        Spacer(Modifier.matchParentSize().pointerInput(Unit) { detectTapGestures {} })
    }
}

@Composable
private fun GameCard(modifier: Modifier, artSize: Dp, titleSize: Dp) {
    val colors = TerminalTheme.colors
    val ink = if (colors.dark) PreviewTint else colors.ink
    val title = stringResource(R.string.terminal_preview_game)
    TerminalPanel(modifier, TerminalCutShape(30.dp, 30.dp), fill = if (colors.dark) colors.ground else PreviewTint, border = ink, borderWidth = 2.dp) {
        BoxWithConstraints(Modifier.fillMaxSize().padding(horizontal = 24.dp, vertical = 12.dp)) {
            val art = minOf(artSize, maxWidth, maxHeight - titleSize - TitleGap)
            Column(Modifier.fillMaxSize(), Arrangement.spacedBy(TitleGap, Alignment.CenterVertically), Alignment.CenterHorizontally) {
                if (art >= MinCrest) GameArt(title, art, ink)
                TerminalBigText(title, titleSize, color = ink)
            }
        }
    }
}

@Composable
private fun GameArt(title: String, size: Dp, ink: Color) {
    if (TerminalTheme.style.crests) {
        Crest(remember { CrestPattern.of(PREVIEW_CREST_SEED) }, ink, Modifier.size(size))
    } else {
        Box(Modifier.size(size), contentAlignment = Alignment.Center) {
            TerminalBigText(initials(title), size * 0.7f, color = ink)
        }
    }
}

/** The first letters of the first two words of [title], in capitals. */
internal fun initials(title: String): String = title.split(' ').filter { it.isNotEmpty() }.take(2).joinToString("") { it.take(1) }.uppercase(Locale.ROOT)

@Composable
private fun ResumeBlock(modifier: Modifier, textSize: Dp, cut: Dp) {
    ResumeButton(stringResource(R.string.pause_menu_resume), onClick = {}, modifier.fillMaxWidth(), size = textSize, cut = cut)
}
