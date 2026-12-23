package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

private val MESSAGE_WIDTH = 480.dp

/** A big [word] for a page that has nothing to show, over the reason and an [action] that helps. */
@Composable
fun TerminalMessage(word: String, message: String?, modifier: Modifier = Modifier, size: Dp = 112.dp, action: @Composable () -> Unit = {}) {
    Column(
        // Scrolls, so that nothing is cut off in a low window
        modifier.verticalScroll(rememberScrollState()).padding(vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        TerminalBigText(word.terminalCaps(), size)
        if (message != null) TerminalText(message, Modifier.widthIn(max = MESSAGE_WIDTH), color = TerminalTheme.colors.dim, textAlign = TextAlign.Center)
        action()
    }
}
