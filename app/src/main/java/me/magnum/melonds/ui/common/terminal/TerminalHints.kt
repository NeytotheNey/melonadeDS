package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.dp
import java.util.Locale

/** What the controller button [key] does; a hint that is not [shown] keeps its place, so the others never move. */
@Immutable
data class TerminalHint(val key: String, val label: String, val shown: Boolean = true)

/** The controller hints under a line, which wrap on narrow screens; they are only there while [visible], which is while keys are in use. */
@Composable
fun TerminalHints(hints: List<TerminalHint>, modifier: Modifier = Modifier, visible: Boolean = terminalKeysInUse(), rule: Boolean = true) {
    if (!visible) return
    val colors = TerminalTheme.colors
    val line = if (rule) Modifier.topLine(colors.line).padding(top = 9.dp) else Modifier
    FlowRow(
        modifier.fillMaxWidth().then(line),
        horizontalArrangement = Arrangement.spacedBy(18.dp, Alignment.End),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        val style = TerminalTheme.typography.mono12
        hints.forEach { hint ->
            val place = if (hint.shown) Modifier else Modifier.alpha(0f).clearAndSetSemantics {}
            Row(place, horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                TerminalText(hint.key, style = style, color = colors.ink, maxLines = 1)
                TerminalText(hint.label.lowercase(Locale.ROOT), style = style, color = colors.dim, maxLines = 1)
            }
        }
    }
}

private fun Modifier.topLine(color: Color): Modifier = drawBehind { drawRect(color, size = size.copy(height = linePx())) }
