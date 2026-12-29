package me.magnum.melonds.ui.settings

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW_BACK
import me.magnum.melonds.ui.common.terminal.TerminalBigText
import me.magnum.melonds.ui.common.terminal.TerminalHint
import me.magnum.melonds.ui.common.terminal.TerminalHints
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps

/** What the header says: the [title], and a [subtitle] where nothing else on the screen names the page; [isPage] is a page alone on the screen. */
internal data class SettingsTitle(val title: String, val subtitle: String? = null, val isPage: Boolean = false)

/** Settings' header: the title and a back box, for touch, which stands before the title of a page alone on the screen. */
@Composable
internal fun SettingsHeader(title: SettingsTitle, sizes: SettingsSizes, onBack: () -> Unit) {
    val margins = Modifier
        .fillMaxWidth()
        .padding(start = sizes.sideMargin.dp, top = sizes.topMargin.dp, end = sizes.sideMargin.dp, bottom = if (sizes.isCompact) 8.dp else 12.dp)
        .heightIn(min = if (sizes.isCompact) 44.dp else if (sizes.isTwoSides) 60.dp else 56.dp)
    if (title.isPage) {
        Row(margins, horizontalArrangement = Arrangement.spacedBy(14.dp), verticalAlignment = Alignment.CenterVertically) {
            BackBox(onBack, isLabeled = false)
            Column(Modifier.weight(1f)) {
                TerminalBigText(title.title, if (title.subtitle == null) 52.dp else 42.dp, Modifier.semantics { heading() }, spacing = 1.dp)
                title.subtitle?.let { TerminalText(it, style = TerminalTheme.typography.mono12, color = TerminalTheme.colors.dim, maxLines = 1) }
            }
        }
        return
    }
    Row(margins, horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically) {
            val size = if (sizes.isCompact) 42.dp else if (sizes.isTwoSides) 76.dp else 66.dp
            TerminalBigText(title.title, size, Modifier.semantics { heading() }, spacing = if (sizes.isCompact) 1.dp else 3.dp)
            title.subtitle?.let { TerminalText(it, style = TerminalTheme.typography.mono13, color = TerminalTheme.colors.dim, maxLines = 1) }
            if (sizes.isTwoSides) {
                val line = TerminalTheme.colors.line
                Spacer(Modifier.weight(1f).height(1.dp).drawBehind { drawRect(line, size = this.size.copy(height = linePx())) })
            }
        }
        BackBox(onBack, isLabeled = true)
    }
}

@Composable
private fun BackBox(onBack: () -> Unit, isLabeled: Boolean) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val back = stringResource(R.string.pixel_hint_back)
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val ink = if (pressed) colors.ink else colors.dim
    Row(
        Modifier
            .testTag("settings_back")
            // A controller has B
            .focusProperties { canFocus = false }
            .terminalBox(if (pressed) colors.pressed else Color.Transparent, colors.line)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onBack)
            .clearAndSetSemantics { contentDescription = back }
            .widthIn(min = 48.dp)
            .heightIn(min = 44.dp)
            .padding(horizontal = 13.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        // On its own, so the font turns it around in right-to-left layouts
        TerminalText(TERMINAL_ARROW_BACK, style = if (isLabeled) typography.mono13 else typography.mono16, color = ink)
        if (isLabeled) TerminalText(back.terminalCaps(), style = typography.mono13.spaced(), color = ink, maxLines = 1)
    }
}

/** Which controller hints show, by where the focus is. */
internal enum class SettingsHintSet {
    /** On the main page, beside the open page. */
    MAIN_SIDE,

    /** On a page. */
    PAGE,

    /** On a page, on a list value, slider or toggle that Left and Right change. */
    PAGE_ADJUST,

    /** In a list setting's panel of values. */
    PANEL,
}

private const val LEFT_RIGHT = "$TERMINAL_ARROW_BACK $TERMINAL_ARROW"

/** The controller hints along the bottom of two-side Settings; the activity shows them only while keys are in use. */
@Composable
internal fun SettingsHints(hintSet: SettingsHintSet, sizes: SettingsSizes) {
    val select = when (hintSet) {
        SettingsHintSet.MAIN_SIDE -> R.string.pixel_hint_open
        SettingsHintSet.PAGE, SettingsHintSet.PAGE_ADJUST -> R.string.pixel_hint_select
        SettingsHintSet.PANEL -> R.string.pixel_hint_pick
    }
    val leftRight = if (hintSet == SettingsHintSet.MAIN_SIDE) R.string.pixel_hint_side else R.string.pixel_hint_adjust
    TerminalHints(
        listOf(
            TerminalHint(LEFT_RIGHT, stringResource(leftRight), shown = hintSet == SettingsHintSet.MAIN_SIDE || hintSet == SettingsHintSet.PAGE_ADJUST),
            TerminalHint("A", stringResource(select)),
            TerminalHint("B", stringResource(R.string.pixel_hint_back)),
        ),
        Modifier.padding(start = sizes.sideMargin.dp, end = sizes.sideMargin.dp, bottom = sizes.bottomMargin.dp),
        visible = true,
    )
}
