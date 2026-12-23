package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp

private val BAR = 3.dp
private val ROW_GAP = 16.dp
private val ROW_END = 12.dp
private val ACTION_SIZE = 48.dp
private const val TICK = "\u2713"

/** What a [TerminalFlatRow] shows at its end. */
sealed interface TerminalRowEnd {
    data object None : TerminalRowEnd

    data object Arrow : TerminalRowEnd

    /** A short text, in [color] unless the row's own colors have to win. */
    data class Value(val text: String, val color: Color = Color.Unspecified) : TerminalRowEnd

    /** An ON or OFF box; the whole row is then the switch. */
    data class Toggle(val on: Boolean) : TerminalRowEnd

    /** A tick while this row is the picked one of a group of choices; the row is then a radio button. */
    data class Check(val picked: Boolean) : TerminalRowEnd

    /** Anything else, given the color readable on the row now and whether the row has its focus look. */
    data class Custom(val content: @Composable (ink: Color, active: Boolean) -> Unit) : TerminalRowEnd
}

/** A second button at the end of a [TerminalFlatRow], with a focus of its own; [popup] is where a menu it opens goes. */
class TerminalRowAction(
    val symbol: String,
    val description: String,
    val onClick: () -> Unit,
    val modifier: Modifier = Modifier,
    val focused: Boolean = false,
    val popup: @Composable () -> Unit = {},
)

/** The symbols of a [TerminalRowAction] that opens a menu, and of one that clears the row's value. */
const val TERMINAL_OPTIONS = "\u22EE"
const val TERMINAL_CLEAR = "\u00D7"

/** A flat menu row: a bar at the start while [focused] or pressed, [leading] art, [title] in capitals over [summary], [end], and a dashed divider that starts after the art; with an [action], [modifier] goes to the part before it. */
@Composable
fun TerminalFlatRow(
    title: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    summary: String? = null,
    end: TerminalRowEnd = TerminalRowEnd.Arrow,
    focused: Boolean = false,
    enabled: Boolean = true,
    danger: Boolean = false,
    divider: Boolean = true,
    minHeight: Dp = 76.dp,
    leadingWidth: Dp = 56.dp,
    titleLines: Int = 1,
    summaryLines: Int = 1,
    action: TerminalRowAction? = null,
    leading: (@Composable () -> Unit)? = null,
    onLongClickLabel: String? = null,
    onLongClick: (() -> Unit)? = null,
) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focused || pressed
    val titleColor = if (active) colors.rowTitle else if (danger) colors.danger else colors.ink
    val detailColor = if (active) colors.rowDetail else colors.dim
    val dividerStart = if (leading != null) BAR + ROW_GAP + leadingWidth + ROW_GAP else 0.dp
    val press = when (end) {
        is TerminalRowEnd.Toggle -> Modifier.toggleable(end.on, interactionSource, indication = null, enabled = enabled, role = Role.Switch, onValueChange = { onClick() })
        is TerminalRowEnd.Check -> Modifier.selectable(end.picked, interactionSource, indication = null, enabled = enabled, role = Role.RadioButton, onClick = onClick)
        else -> Modifier.combinedClickable(
            interactionSource,
            indication = null,
            enabled = enabled,
            role = Role.Button,
            onLongClickLabel = onLongClickLabel,
            onLongClick = onLongClick,
            onClick = onClick,
        )
    }
    val look = Modifier
        .fillMaxWidth()
        .then(if (active) Modifier.focusedRow(colors) else Modifier)
        .then(if (divider) Modifier.terminalDashedDivider(colors.line, dividerStart) else Modifier)
    val body: @Composable (Modifier) -> Unit = { place ->
        Row(
            place
                .then(press)
                .fadedUnless(enabled)
                .heightIn(min = minHeight)
                .padding(start = BAR + ROW_GAP, top = 8.dp, end = if (action == null) ROW_END else 0.dp, bottom = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(ROW_GAP),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            if (leading != null) Box(Modifier.width(leadingWidth), contentAlignment = Alignment.Center) { leading() }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                TerminalText(title.terminalCaps(), style = typography.mono16.spaced(), color = titleColor, maxLines = titleLines)
                if (summary != null) TerminalText(summary, style = typography.mono13, color = detailColor, maxLines = summaryLines)
            }
            RowEnd(end, colors, active)
        }
    }
    if (action == null) {
        body(modifier.then(look))
    } else {
        Row(look, verticalAlignment = Alignment.CenterVertically) {
            body(modifier.weight(1f))
            RowActionButton(action, active)
        }
    }
}

@Composable
private fun RowActionButton(action: TerminalRowAction, isRowActive: Boolean) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val ink = if (action.focused || pressed || isRowActive) colors.ink else colors.dim
    Box(
        action.modifier
            .terminalBox(if (pressed) colors.pressed else Color.Transparent)
            .then(if (action.focused) Modifier.terminalBox(border = colors.ink, borderWidth = FOCUS_WIDTH, borderInset = FOCUS_INSET) else Modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = action.onClick)
            .size(ACTION_SIZE),
        contentAlignment = Alignment.Center,
    ) {
        TerminalText(action.symbol, Modifier.clearAndSetSemantics { contentDescription = action.description }, TerminalTheme.typography.mono16, ink)
        action.popup()
    }
}

@Composable
private fun RowEnd(end: TerminalRowEnd, colors: TerminalColors, active: Boolean) {
    // Only the light theme fills the row with the accent, where no other color stays readable
    val onFill = active && !colors.dark
    when (end) {
        TerminalRowEnd.None -> Unit
        TerminalRowEnd.Arrow -> TerminalText(TERMINAL_ARROW, Modifier.clearAndSetSemantics {}, style = TerminalTheme.typography.mono16, color = if (active) colors.rowDetail else colors.dim)
        is TerminalRowEnd.Value -> TerminalText(end.text, style = TerminalTheme.typography.mono13, color = if (onFill || end.color == Color.Unspecified) colors.ink else end.color, maxLines = 1)
        is TerminalRowEnd.Toggle -> ToggleBox(end.on, toggleLook(end.on, onFill = onFill, pressed = false), focused = false)
        // Always laid out, so the texts never rewrap when another row is picked
        is TerminalRowEnd.Check -> TerminalText(TICK, Modifier.alpha(if (end.picked) 1f else 0f).clearAndSetSemantics {}, TerminalTheme.typography.mono16, if (active) colors.rowTitle else colors.ink)
        is TerminalRowEnd.Custom -> end.content(if (active) colors.rowDetail else colors.dim, active)
    }
}

internal fun Modifier.focusedRow(colors: TerminalColors): Modifier = drawBehind {
    drawRect(colors.rowFill)
    val bar = linePx(BAR)
    drawRect(colors.rowBar, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - bar else 0f, 0f), Size(bar, size.height))
}
