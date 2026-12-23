package me.magnum.melonds.ui.common.component.dialog

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.DetachedDialog
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme

internal val DIALOG_PADDING = 16.dp

// Over a keyboard in a low window, the title's room goes to the content
private val TITLE_MIN_HEIGHT = 230.dp

@Composable
fun BaseDialog(
    title: String,
    onDismiss: () -> Unit,
    content: @Composable (PaddingValues) -> Unit,
    buttons: (@Composable () -> Unit)? = null,
    allowContentScroll: Boolean = true,
) {
    DetachedDialog(onDismissRequest = onDismiss) {
        DialogPanel(title, Modifier.safeDrawingPadding(), allowContentScroll, buttons) {
            content(PaddingValues(horizontal = DIALOG_PADDING))
        }
    }
}

/** The box of every dialog: [title] over [content], which scrolls by itself unless it is a list, and [buttons] at the bottom end. */
@Composable
internal fun DialogPanel(
    title: String,
    modifier: Modifier = Modifier,
    isScrollable: Boolean = true,
    buttons: (@Composable () -> Unit)? = null,
    content: @Composable () -> Unit,
) {
    val colors = TerminalTheme.colors
    BoxWithConstraints(modifier) {
        val isTitleShown = maxHeight >= TITLE_MIN_HEIGHT
        TerminalPanel(Modifier.fillMaxWidth(), fill = colors.ground, border = colors.segmentLine) {
            // The line around it stays clear of the rows' focus fill
            Column(Modifier.fillMaxWidth().padding(1.dp)) {
                if (isTitleShown) {
                    val titleModifier = Modifier.padding(start = DIALOG_PADDING, top = 14.dp, end = DIALOG_PADDING, bottom = 8.dp).semantics { heading() }
                    TerminalText(title, titleModifier, TerminalTheme.typography.title, colors.ink, maxLines = 2)
                }
                val scroll = if (isScrollable) Modifier.verticalScroll(rememberScrollState()) else Modifier
                Column(Modifier.weight(1f, fill = false).padding(top = if (isTitleShown) 0.dp else 12.dp).then(scroll)) { content() }
                if (buttons != null) {
                    FlowRow(
                        Modifier.fillMaxWidth().padding(horizontal = DIALOG_PADDING, vertical = 12.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        buttons()
                    }
                }
            }
        }
    }
}

@Composable
fun DialogButton(
    text: String,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    onClick: () -> Unit,
) {
    val focus = rememberPixelFocus()
    TerminalBoxButton(text, onClick, modifier.then(focus.modifier), focused = focus.showsRing, enabled = enabled, compact = true)
}
