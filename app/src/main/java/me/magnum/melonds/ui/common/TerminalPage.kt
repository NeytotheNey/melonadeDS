package me.magnum.melonds.ui.common

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.add
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material3.SnackbarData
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalFlatRow
import me.magnum.melonds.ui.common.terminal.TerminalMessage
import me.magnum.melonds.ui.common.terminal.TerminalPanel
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.settings.SettingsHeader
import me.magnum.melonds.ui.settings.SettingsSizes
import me.magnum.melonds.ui.settings.SettingsTitle

/** A whole screen outside Settings with Settings' header, a row of [actions] under it, and [content] that keeps the padding it is given free at its bottom. */
@Composable
fun TerminalPage(
    title: String,
    onBack: () -> Unit,
    modifier: Modifier = Modifier,
    subtitle: String? = null,
    snackbarHostState: SnackbarHostState? = null,
    actions: (@Composable () -> Unit)? = null,
    content: @Composable (PaddingValues) -> Unit,
) {
    BoxWithConstraints(modifier.fillMaxSize().background(TerminalTheme.colors.ground)) {
        val sizes = SettingsSizes(maxWidth.value.toInt(), maxHeight.value.toInt())
        val insets = WindowInsets.safeDrawing
        Column(Modifier.fillMaxSize().windowInsetsPadding(insets.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Top))) {
            SettingsHeader(SettingsTitle(title.terminalCaps(), subtitle, isPage = !sizes.isTwoSides), sizes, onBack)
            if (actions != null) {
                FlowRow(
                    Modifier.fillMaxWidth().padding(start = sizes.sideMargin.dp, end = sizes.sideMargin.dp, bottom = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) { actions() }
            }
            Box(Modifier.weight(1f).fillMaxWidth().padding(horizontal = sizes.sideMargin.dp)) {
                content(insets.only(WindowInsetsSides.Bottom).add(WindowInsets(bottom = sizes.bottomMargin.dp)).asPaddingValues())
            }
        }
        if (snackbarHostState != null) {
            SnackbarHost(
                snackbarHostState,
                Modifier.align(Alignment.BottomCenter).windowInsetsPadding(insets).padding(sizes.sideMargin.dp),
            ) { TerminalSnackbar(it) }
        }
    }
}

/** A button of a page's row of actions. */
@Composable
fun TerminalPageAction(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val focus = rememberPixelFocus()
    TerminalBoxButton(text, onClick, modifier.then(focus.modifier), focused = focus.showsRing, compact = true)
}

/** A row of a page without options, which opens or picks something. */
@Composable
fun TerminalPageRow(title: String, onClick: () -> Unit, modifier: Modifier = Modifier, summary: String? = null, end: TerminalRowEnd = TerminalRowEnd.Arrow, leading: (@Composable () -> Unit)? = null) {
    val focus = rememberPixelFocus()
    TerminalFlatRow(
        title = title,
        onClick = onClick,
        modifier = modifier.then(focus.modifier),
        summary = summary,
        end = end,
        focused = focus.showsRing,
        minHeight = PAGE_ROW_HEIGHT,
        titleLines = 2,
        summaryLines = 2,
        leadingWidth = 48.dp,
        leading = leading,
    )
}

/** What a page shows while its content loads. */
@Composable
fun TerminalLoading(modifier: Modifier = Modifier) {
    TerminalMessage(stringResource(R.string.info_loading), null, modifier, size = 66.dp)
}

/** What a dialog shows while the user has to wait. */
@Composable
fun TerminalLoadingBox() {
    TerminalPanel(fill = TerminalTheme.colors.ground, border = TerminalTheme.colors.segmentLine) {
        TerminalBigText(stringResource(R.string.info_loading), 42.dp, Modifier.padding(horizontal = 28.dp, vertical = 20.dp), spacing = 1.dp)
    }
}

@Composable
private fun TerminalSnackbar(data: SnackbarData) {
    val colors = TerminalTheme.colors
    TerminalPanel(Modifier.widthIn(max = 600.dp).fillMaxWidth(), fill = colors.ground, border = colors.segmentLine) {
        Row(Modifier.padding(start = 16.dp, top = 8.dp, end = 8.dp, bottom = 8.dp), Arrangement.spacedBy(12.dp), Alignment.CenterVertically) {
            TerminalText(data.visuals.message, Modifier.weight(1f).padding(vertical = 8.dp), color = colors.ink)
            data.visuals.actionLabel?.let { TerminalPageAction(it, data::performAction) }
        }
    }
}
