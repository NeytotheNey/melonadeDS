package me.magnum.melonds.ui.common

import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TERMINAL_OPTIONS
import me.magnum.melonds.ui.common.terminal.TerminalFlatRow
import me.magnum.melonds.ui.common.terminal.TerminalMenu
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowAction
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd

/** The least height of the rows of [TerminalPage]s, lower than the library's as they have no art. */
internal val PAGE_ROW_HEIGHT = 60.dp

/** A flat row with the options of [menu] behind a button at its end and behind the Menu key, or without either when [menu] is empty. */
@Composable
fun TerminalMenuRow(
    title: String,
    onClick: () -> Unit,
    menu: List<TerminalMenuItem>,
    summary: String? = null,
    end: TerminalRowEnd = TerminalRowEnd.Arrow,
    titleLines: Int = Int.MAX_VALUE,
    summaryLines: Int = Int.MAX_VALUE,
) {
    var isMenuOpen by remember { mutableStateOf(false) }
    val mainFocusRequester = remember { FocusRequester() }
    val optionsFocusRequester = remember { FocusRequester() }
    val focus = rememberPixelFocus()
    val optionsFocus = rememberPixelFocus()
    val menuKey = Modifier.onKeyEvent {
        val opens = menu.isNotEmpty() && it.type == KeyEventType.KeyDown && it.key == Key.Menu
        if (opens) isMenuOpen = true
        opens
    }
    val options = TerminalRowAction(
        symbol = TERMINAL_OPTIONS,
        description = stringResource(R.string.options),
        onClick = { isMenuOpen = true },
        modifier = Modifier.focusRequester(optionsFocusRequester).focusProperties { start = mainFocusRequester }.then(optionsFocus.modifier),
        focused = optionsFocus.showsRing,
    ) {
        TerminalMenu(
            expanded = isMenuOpen,
            onDismissRequest = { isMenuOpen = false },
            items = menu.map { item ->
                TerminalMenuItem(item.text, item.enabled) {
                    isMenuOpen = false
                    item.onClick()
                }
            },
        )
    }
    TerminalFlatRow(
        title = title,
        onClick = onClick,
        modifier = menuKey
            .focusRequester(mainFocusRequester)
            .focusProperties { if (menu.isNotEmpty()) this.end = optionsFocusRequester }
            .then(focus.modifier),
        summary = summary,
        end = end,
        focused = focus.showsRing,
        minHeight = PAGE_ROW_HEIGHT,
        titleLines = titleLines,
        summaryLines = summaryLines,
        action = options.takeIf { menu.isNotEmpty() },
    )
}
