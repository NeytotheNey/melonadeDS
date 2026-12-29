package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.selection.selectable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.compositeOver
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R

/** One value of a row of choices, filled when [selected]; [detail] is a count after the text, and [role] is a tab unless it picks a value. */
@Composable
fun TerminalSegment(
    text: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    detail: String? = null,
    focused: Boolean = false,
    role: Role = Role.Tab,
) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val look = when {
        selected -> ControlLook(colors.selected, colors.selected, colors.onSelected, solid = true)
        else -> ControlLook(if (pressed) colors.pressed else Color.Transparent, colors.segmentLine, if (focused || pressed) colors.ink else colors.segmentText)
    }
    val style = TerminalTheme.typography.mono13.spaced()
    Row(
        modifier
            .controlBox(look, focused, colors.ink)
            .selectable(selected, interactionSource, indication = null, role = role, onClick = onClick)
            .widthIn(min = CONTROL_HEIGHT)
            .heightIn(min = CONTROL_HEIGHT)
            .padding(horizontal = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(text.terminalCaps(), Modifier.weight(1f, fill = false), style, look.ink, maxLines = 1)
        if (detail != null) TerminalText(detail, style = style, color = look.ink, maxLines = 1)
    }
}

/** The [tabs] in a row, between L and R boxes that step through them while [showSteps]; the boxes take touches only. */
@Composable
fun TerminalTabRow(
    previousTag: String,
    nextTag: String,
    onStep: (Int) -> Unit,
    modifier: Modifier = Modifier,
    showSteps: Boolean = terminalShowsTabSteps(),
    tabs: @Composable RowScope.() -> Unit,
) {
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        if (showSteps) TabStep("L", stringResource(R.string.pixel_previous_tab), previousTag) { onStep(-1) }
        tabs()
        if (showSteps) TabStep("R", stringResource(R.string.pixel_next_tab), nextTag) { onStep(1) }
    }
}

@Composable
private fun TabStep(key: String, description: String, tag: String, onClick: () -> Unit) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    Box(
        Modifier
            .testTag(tag)
            .focusProperties { canFocus = false }
            .terminalBox(if (pressed) colors.pressed.compositeOver(colors.ground) else colors.ground, colors.segmentLine)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .widthIn(min = CONTROL_HEIGHT)
            .heightIn(min = CONTROL_HEIGHT),
        contentAlignment = Alignment.Center,
    ) {
        TerminalText(key, Modifier.clearAndSetSemantics { contentDescription = description }, TerminalTheme.typography.mono13, colors.ink, maxLines = 1)
    }
}
