package me.magnum.melonds.ui.common.component.text

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced

/** What stands in the middle of [modifier]'s room while its content loads. */
@Composable
internal fun LoadingText(modifier: Modifier = Modifier) {
    Box(modifier.padding(16.dp), contentAlignment = Alignment.Center) {
        TerminalText(stringResource(R.string.info_loading), style = TerminalTheme.typography.mono13.spaced(), color = TerminalTheme.colors.dim)
    }
}
