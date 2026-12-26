package me.magnum.melonds.ui.romlist.ui

import android.view.KeyEvent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme

/** One button of a [TerminalDialog]. */
internal class DialogAction(val text: String, val onClick: () -> Unit)

/** A box over the library with a [title], [content] that scrolls when it is long, and [actions] one below the other, of which the one at [initialFocus] takes the focus of keys. */
@Composable
internal fun TerminalDialog(title: String?, actions: List<DialogAction>, onDismissRequest: () -> Unit, initialFocus: Int = 0, content: @Composable () -> Unit) {
    // A dialog can open by itself while a key is held, as the one that started the app, and its repeats would press a button
    val carriedOverKeyFilter = remember { CarriedOverKeyFilter() }
    Dialog(onDismissRequest) {
        val colors = TerminalTheme.colors
        TerminalPanel(
            Modifier
                .widthIn(max = 480.dp)
                .fillMaxWidth()
                .onPreviewKeyEvent { event -> event.nativeKeyEvent.let { carriedOverKeyFilter.shouldIgnore(it.keyCode, it.action == KeyEvent.ACTION_DOWN, it.repeatCount) } },
            fill = colors.ground,
            border = colors.segmentLine,
        ) {
            Column(Modifier.padding(20.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                if (title != null) TerminalText(title, Modifier.semantics { heading() }, TerminalTheme.typography.title, colors.ink)
                Box(Modifier.weight(1f, fill = false).verticalScroll(rememberScrollState())) { content() }
                // Without a button, nothing may ask for the focus
                if (actions.isNotEmpty()) DialogButtons(actions, initialFocus)
            }
        }
    }
}

@Composable
private fun DialogButtons(actions: List<DialogAction>, initialFocus: Int) {
    val focusRequester = rememberKeyFocusRequester()
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        actions.forEachIndexed { index, action ->
            val focus = rememberPixelFocus()
            TerminalBoxButton(
                text = action.text,
                onClick = action.onClick,
                modifier = Modifier.then(if (index == initialFocus) Modifier.focusRequester(focusRequester) else Modifier).then(focus.modifier).fillMaxWidth(),
                focused = focus.showsRing,
            )
        }
    }
}
