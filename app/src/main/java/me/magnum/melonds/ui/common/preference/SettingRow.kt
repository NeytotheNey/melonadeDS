package me.magnum.melonds.ui.common.preference

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TerminalDashedLine
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps

internal val SETTING_ROW_PADDING = 16.dp

/** The width of a selector or slider that stands beside its title, as in Settings. */
internal val WIDE_CONTROL_WIDTH = 288.dp

/** The least room a title keeps beside a wide control before the control goes under it. */
private val MIN_TEXT_WIDTH = 220.dp
private val CONTROL_GAP = 12.dp
private val BELOW_GAP = 8.dp
private const val DISABLED_ALPHA = 0.4f

// A disabled row's summary often says why, so it stays readable
private const val DISABLED_SUMMARY_ALPHA = 0.65f

/** A row as on the pages of Settings: [title] over [summary] with [control] at the end, or under them if it [isControlWide] and the room is small; the caller's [modifier] takes the focus and the press. */
@Composable
internal fun SettingRow(
    title: String,
    summary: String?,
    active: Boolean,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
    summaryMaxLines: Int = Int.MAX_VALUE,
    isControlWide: Boolean = false,
    control: @Composable () -> Unit = {},
) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    Box(
        modifier
            .fillMaxWidth()
            .activeRow(active)
            .heightIn(min = 55.dp)
            .padding(horizontal = horizontalPadding, vertical = 5.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        TextsAndControl(
            isControlWide = isControlWide,
            texts = {
                Column {
                    TerminalText(title, Modifier.fadedUnless(enabled, DISABLED_ALPHA), typography.title, if (active) colors.rowTitle else colors.ink)
                    if (summary != null) {
                        val summaryModifier = Modifier.fadedUnless(enabled, DISABLED_SUMMARY_ALPHA)
                        TerminalText(summary, summaryModifier, typography.mono12, if (active) colors.rowDetail else colors.dim, summaryMaxLines)
                    }
                }
            },
            control = { Box { control() } },
        )
    }
}

private fun Modifier.fadedUnless(enabled: Boolean, alpha: Float) = if (enabled) this else alpha(alpha)

@Composable
private fun TextsAndControl(isControlWide: Boolean, texts: @Composable () -> Unit, control: @Composable () -> Unit) {
    Layout(listOf(texts, control)) { (textMeasurables, controlMeasurables), constraints ->
        val width = constraints.maxWidth
        val gap = CONTROL_GAP.roundToPx()
        val isBelow = isControlWide && width - WIDE_CONTROL_WIDTH.roundToPx() - gap < MIN_TEXT_WIDTH.roundToPx()
        val controlConstraints = when {
            isBelow -> Constraints.fixedWidth(width)
            isControlWide -> Constraints.fixedWidth(WIDE_CONTROL_WIDTH.roundToPx())
            else -> Constraints(maxWidth = width)
        }
        val controlPlaceable = controlMeasurables.single().measure(controlConstraints)
        val besideWidth = if (isBelow || controlPlaceable.width == 0) 0 else controlPlaceable.width + gap
        val textPlaceable = textMeasurables.single().measure(Constraints.fixedWidth((width - besideWidth).coerceAtLeast(0)))
        val belowTop = textPlaceable.height + BELOW_GAP.roundToPx()
        val height = if (isBelow) belowTop + controlPlaceable.height else maxOf(textPlaceable.height, controlPlaceable.height)
        layout(width, height) {
            if (isBelow) {
                textPlaceable.placeRelative(0, 0)
                controlPlaceable.placeRelative(0, belowTop)
            } else {
                textPlaceable.placeRelative(0, (height - textPlaceable.height) / 2)
                controlPlaceable.placeRelative(width - controlPlaceable.width, (height - controlPlaceable.height) / 2)
            }
        }
    }
}

/** The fill and the bar at the start of a row that has the focus or is pressed. */
@Composable
internal fun Modifier.activeRow(active: Boolean): Modifier {
    if (!active) return this
    val colors = TerminalTheme.colors
    return drawBehind {
        drawRect(colors.rowFill)
        val bar = linePx(3.dp)
        drawRect(colors.rowBar, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - bar else 0f, 0f), Size(bar, size.height))
    }
}

/** The arrow at the end of a row that opens something. */
@Composable
internal fun SettingRowArrow(active: Boolean) {
    val colors = TerminalTheme.colors
    TerminalText(TERMINAL_ARROW, Modifier.clearAndSetSemantics {}, TerminalTheme.typography.mono16, if (active) colors.rowDetail else colors.dim)
}

/** The label over a group of rows, with a dashed line from its text to the end. */
@Composable
internal fun SettingGroupLabel(text: String, modifier: Modifier = Modifier, horizontalPadding: Dp = SETTING_ROW_PADDING) {
    Row(
        modifier.fillMaxWidth().padding(start = horizontalPadding, top = 14.dp, end = horizontalPadding, bottom = 4.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(text.terminalCaps(), Modifier.semantics { heading() }, TerminalTheme.typography.mono12.spaced(0.08f), TerminalTheme.colors.dim)
        TerminalDashedLine(Modifier.weight(1f))
    }
}
