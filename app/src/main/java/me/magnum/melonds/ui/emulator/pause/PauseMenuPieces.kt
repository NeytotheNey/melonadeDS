package me.magnum.melonds.ui.emulator.pause

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.toggleable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.terminal.ControlLook
import me.magnum.melonds.ui.common.terminal.FOCUS_WIDTH
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.ToggleBox
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.common.terminal.toggleLook

private val ACTION_SIDE = 18.dp
private val ACTION_ARROW_GAP = 10.dp
private const val ACTION_FONT = 14f
private const val ACTION_SPACING = 0.08f

/** How an action's label is set, and the least height its box then needs. */
internal class ActionLabel(val spacing: Float, val minHeight: Dp)

/** Sets [label] in one line of a box [width] wide, without letter spacing if it takes that, else in two. */
internal fun fitActionLabel(label: String, width: Dp, fontScale: Float): ActionLabel {
    fun fits(spacing: Float): Boolean = monoWidth(label.length + 1, ACTION_FONT, spacing, fontScale) <= width - ACTION_SIDE * 2 - ACTION_ARROW_GAP
    val spacing = if (!fits(ACTION_SPACING) && fits(0f)) 0f else ACTION_SPACING
    val textHeight = monoHeight(if (fits(spacing)) 1 else 2, ACTION_FONT, fontScale)
    return ActionLabel(spacing, maxOf(44.dp, textHeight + 13.dp))
}

/** The kit's box button with an arrow, but as low as [minHeight] and with a long label on two lines; a [danger] one is outlined in red and fills with it. */
@Composable
internal fun PauseActionButton(text: String, spacing: Float, onClick: () -> Unit, focused: Boolean, minHeight: Dp, modifier: Modifier = Modifier, danger: Boolean = false) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focused || pressed
    val onDanger = if (colors.dark) Color.Black else Color.White
    val look = when {
        danger && active -> ControlLook(colors.danger, colors.danger, onDanger)
        danger -> ControlLook(Color.Transparent, colors.danger, colors.danger)
        active -> ControlLook(if (pressed && colors.dark) colors.pressed else colors.rowFill, colors.rowBar, colors.rowTitle)
        else -> ControlLook(Color.Transparent, colors.line, colors.ink)
    }
    val arrowColor = if (danger) look.ink else if (active) colors.rowDetail else colors.dim
    val style = TerminalTheme.typography.mono14.spaced(spacing)
    Row(
        modifier
            .terminalBox(look.fill, look.border, borderWidth = if (active || danger) FOCUS_WIDTH else 1.dp)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .heightIn(min = minHeight)
            .padding(horizontal = ACTION_SIDE, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(ACTION_ARROW_GAP),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(text.terminalCaps(), Modifier.weight(1f), style, look.ink, maxLines = 2)
        TerminalText(TERMINAL_ARROW, Modifier.clearAndSetSemantics {}, style, arrowColor, maxLines = 1)
    }
}

private val ROW_BAR = 3.dp
private val ROW_GAP = 16.dp

/** The kit's flat row, but with a summary that wraps: a switch when [on] is given, else with an arrow. */
@Composable
internal fun PauseMenuRow(title: String, summary: String, on: Boolean?, onClick: () -> Unit, focused: Boolean, minHeight: Dp, modifier: Modifier = Modifier) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focused || pressed
    val press = if (on != null) {
        Modifier.toggleable(on, interactionSource, indication = null, role = Role.Switch, onValueChange = { onClick() })
    } else {
        Modifier.clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
    }
    Row(
        modifier
            .fillMaxWidth()
            .then(if (active) Modifier.activeRow(colors.rowFill, colors.rowBar) else Modifier)
            .terminalDashedDivider(colors.line)
            .then(press)
            .heightIn(min = minHeight)
            .padding(start = ROW_BAR + ROW_GAP, top = 8.dp, end = 12.dp, bottom = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(ROW_GAP),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            TerminalText(title.terminalCaps(), style = typography.mono16.spaced(), color = if (active) colors.rowTitle else colors.ink, maxLines = 1)
            TerminalText(summary, style = typography.mono13, color = if (active) colors.rowDetail else colors.dim, maxLines = 2)
        }
        if (on != null) {
            // Only the light theme fills the row with the accent
            ToggleBox(on, toggleLook(on, onFill = active && !colors.dark, pressed = false), focused = false)
        } else {
            TerminalText(TERMINAL_ARROW, Modifier.clearAndSetSemantics {}, typography.mono16, if (active) colors.rowDetail else colors.dim)
        }
    }
}

private fun Modifier.activeRow(fill: Color, bar: Color): Modifier = drawBehind {
    drawRect(fill)
    val width = linePx(ROW_BAR)
    drawRect(bar, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - width else 0f, 0f), Size(width, size.height))
}

/** How far the edge of a list that scrolls on is faded. */
internal val SCROLL_EDGE = 18.dp

// What is left of the list in each step, from the inside to its edge
private val EdgeSteps = floatArrayOf(0.7f, 0.45f, 0.2f)

/** Fades the list in whole steps at an edge it goes on past, so a row cut there reads as more to come. */
internal fun Modifier.steppedScrollEdges(scroll: ScrollState): Modifier = graphicsLayer {
    compositingStrategy = if (scroll.maxValue > 0) CompositingStrategy.Offscreen else CompositingStrategy.Auto
}.drawWithContent {
    drawContent()
    // A list a little too long, from rounding, stays clear
    val above = minOf(SCROLL_EDGE.toPx(), scroll.value.toFloat())
    val below = minOf(SCROLL_EDGE.toPx(), (scroll.maxValue - scroll.value).toFloat())
    if (scroll.maxValue <= 2.dp.toPx()) return@drawWithContent
    EdgeSteps.forEachIndexed { index, alpha ->
        val fromEdge = EdgeSteps.size - 1 - index
        val upper = above / EdgeSteps.size
        val lower = below / EdgeSteps.size
        val keep = Color.Black.copy(alpha = alpha)
        drawRect(keep, Offset(0f, fromEdge * upper), Size(size.width, upper), blendMode = BlendMode.DstIn)
        drawRect(keep, Offset(0f, size.height - (fromEdge + 1) * lower), Size(size.width, lower), blendMode = BlendMode.DstIn)
    }
}
