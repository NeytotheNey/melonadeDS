package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme

/** One button of a [TerminalDialog]. */
internal class DialogAction(val text: String, val onClick: () -> Unit)

/** A box over the library with a [title], [content] that scrolls when it is long, and [actions] one below the other, of which the first takes the focus of keys. */
@Composable
internal fun TerminalDialog(title: String?, actions: List<DialogAction>, onDismissRequest: () -> Unit, content: @Composable () -> Unit) {
    Dialog(onDismissRequest) {
        val colors = TerminalTheme.colors
        TerminalPanel(Modifier.widthIn(max = 480.dp).fillMaxWidth(), fill = colors.ground, border = colors.segmentLine) {
            Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                if (title != null) TerminalText(title, Modifier.semantics { heading() }, TerminalTheme.typography.title, colors.ink)
                Box(Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState())) { content() }
                // Without a button, nothing may ask for the focus
                if (actions.isNotEmpty()) DialogButtons(actions)
            }
        }
    }
}

@Composable
private fun DialogButtons(actions: List<DialogAction>) {
    val firstFocusRequester = rememberKeyFocusRequester()
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        actions.forEachIndexed { index, action ->
            val focus = rememberPixelFocus()
            TerminalBoxButton(
                text = action.text,
                onClick = action.onClick,
                modifier = Modifier.then(if (index == 0) Modifier.focusRequester(firstFocusRequester) else Modifier).then(focus.modifier).fillMaxWidth(),
                focused = focus.showsRing,
            )
        }
    }
}
