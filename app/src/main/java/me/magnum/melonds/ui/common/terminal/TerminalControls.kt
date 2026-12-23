package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.selection.toggleable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R

private val TOGGLE_WIDTH = 76.dp

/** An ON or OFF box that is a switch of its own; it needs a content description, and a row that is the switch uses [TerminalRowEnd.Toggle] instead. */
@Composable
fun TerminalToggle(on: Boolean, onToggle: (Boolean) -> Unit, modifier: Modifier = Modifier, focused: Boolean = false, enabled: Boolean = true) {
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val press = Modifier.toggleable(on, interactionSource, indication = null, enabled = enabled, role = Role.Switch, onValueChange = onToggle)
    ToggleBox(on, toggleLook(on, onFill = false, pressed), focused, modifier.fadedUnless(enabled).then(press))
}

/** The look of a toggle; [onFill] is for the light theme's accent row, where the pale line and dim text would vanish. */
@Composable
internal fun toggleLook(on: Boolean, onFill: Boolean, pressed: Boolean): ControlLook {
    val colors = TerminalTheme.colors
    return when {
        on -> ControlLook(colors.selected, colors.selected, colors.onSelected, solid = true)
        onFill -> ControlLook(Color.Transparent, colors.ink, colors.ink)
        else -> ControlLook(if (pressed) colors.pressed else Color.Transparent, colors.line, if (pressed) colors.ink else colors.dim)
    }
}

@Composable
internal fun ToggleBox(on: Boolean, look: ControlLook, focused: Boolean, modifier: Modifier = Modifier) {
    Box(
        modifier.controlBox(look, focused, TerminalTheme.colors.ink).widthIn(min = TOGGLE_WIDTH).heightIn(min = CONTROL_HEIGHT),
        contentAlignment = Alignment.Center,
    ) {
        val text = stringResource(if (on) R.string.terminal_on else R.string.terminal_off)
        // The switch's own state already says on or off
        TerminalText(text.terminalCaps(), Modifier.clearAndSetSemantics {}, TerminalTheme.typography.mono13.spaced(), look.ink, maxLines = 1)
    }
}

/** Whole cells under a selector's value: [lit] of [total]. */
data class TerminalCells(val lit: Int, val total: Int)

/** A value between two arrow boxes that step it, with [cells] under it where it is a scale; its arrows take touches only, so the screen handles left and right while it is [focused]. */
@Composable
fun TerminalSelector(
    label: String,
    value: String,
    onPrevious: () -> Unit,
    onNext: () -> Unit,
    modifier: Modifier = Modifier,
    cells: TerminalCells? = null,
    focused: Boolean = false,
    enabled: Boolean = true,
) {
    val colors = TerminalTheme.colors
    val line = if (focused) colors.ink else colors.line
    // Over the arrows, whose pressed fill would hide it
    val frame = Modifier.terminalFrameOver(line, if (focused) FOCUS_WIDTH else 1.dp)
    Row(modifier.fadedUnless(enabled).then(frame).height(IntrinsicSize.Min)) {
        SelectorArrow(TERMINAL_ARROW_BACK, stringResource(R.string.terminal_previous_value, label), enabled, onPrevious)
        SelectorLine(line)
        Column(
            Modifier
                .weight(1f)
                .heightIn(min = CONTROL_HEIGHT)
                .padding(horizontal = 6.dp, vertical = 4.dp)
                .semantics(mergeDescendants = true) {
                    contentDescription = label
                    stateDescription = value
                },
            verticalArrangement = Arrangement.spacedBy(5.dp, Alignment.CenterVertically),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            TerminalText(value.terminalCaps(), Modifier.clearAndSetSemantics {}, TerminalTheme.typography.mono13, colors.ink, maxLines = 1)
            if (cells != null) CellBar(cells.lit, cells.total, colors.selected, Modifier.widthIn(max = SELECTOR_CELL * cells.total), height = 6.dp)
        }
        SelectorLine(line)
        SelectorArrow(TERMINAL_ARROW, stringResource(R.string.terminal_next_value, label), enabled, onNext)
    }
}

private val SELECTOR_CELL = 16.dp

@Composable
private fun SelectorLine(color: Color) {
    Spacer(Modifier.width(1.dp).fillMaxHeight().drawBehind { drawRect(color) })
}

@Composable
private fun SelectorArrow(arrow: String, description: String, enabled: Boolean, onClick: () -> Unit) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    Box(
        Modifier
            .focusProperties { canFocus = false }
            .terminalBox(if (pressed) colors.pressed else Color.Transparent)
            .clickable(interactionSource, indication = null, enabled = enabled, role = Role.Button, onClick = onClick)
            .width(CONTROL_HEIGHT)
            .heightIn(min = CONTROL_HEIGHT)
            .fillMaxHeight(),
        contentAlignment = Alignment.Center,
    ) {
        TerminalText(arrow, Modifier.clearAndSetSemantics { contentDescription = description }, TerminalTheme.typography.mono16, if (pressed) colors.ink else colors.dim)
    }
}

/** A bar of whole cells, [lit] of [total] in [color], with one cell for several steps past [maxCells]; the number belongs in a text beside it. */
@Composable
fun CellBar(lit: Int, total: Int, color: Color, modifier: Modifier = Modifier, height: Dp = 12.dp, maxCells: Int = 24) {
    val off = TerminalTheme.colors.cellOff
    val cells = cellCount(total, maxCells)
    val litCells = litCellCount(lit, total, cells)
    Spacer(
        modifier.fillMaxWidth().height(height).drawWithCache {
            val row = cellRow(size.width.toInt(), cells, linePx(CELL_GAP).toInt())
            onDrawBehind {
                for (cell in 0 until cells) {
                    val start = row.start(cell).toFloat()
                    val x = if (layoutDirection == LayoutDirection.Rtl) size.width - start - row.cellWidth else start
                    drawRect(if (cell < litCells) color else off, Offset(x, 0f), Size(row.cellWidth.toFloat(), size.height))
                }
            }
        },
    )
}

private val CELL_GAP = 2.dp

/** One cell for each of [total] steps, at most [maxCells]. */
internal fun cellCount(total: Int, maxCells: Int): Int = total.coerceIn(0, maxCells.coerceAtLeast(1))

/** How many of [cells] are lit for [lit] of [total]: at least one once anything is, and all of them only when everything is. */
internal fun litCellCount(lit: Int, total: Int, cells: Int): Int = when {
    cells <= 0 || lit <= 0 -> 0
    lit >= total -> cells
    else -> (lit.toLong() * cells / total).toInt().coerceIn(1, (cells - 1).coerceAtLeast(1))
}

/** Equal cells in whole pixels; the pixels left over widen the gaps between them. */
internal class CellRow(val cellWidth: Int, private val gap: Int, private val leftover: Int, private val gaps: Int) {
    fun start(cell: Int): Int = cell * (cellWidth + gap) + if (gaps > 0) cell * leftover / gaps else 0
}

internal fun cellRow(width: Int, cells: Int, gap: Int): CellRow {
    if (cells <= 0) return CellRow(0, 0, 0, 0)
    val gaps = cells - 1
    // A bar too narrow for its gaps does without them
    val usedGap = if (width - gaps * gap >= cells) gap else 0
    val room = (width - gaps * usedGap).coerceAtLeast(0)
    return CellRow(room / cells, usedGap, room % cells, gaps)
}
