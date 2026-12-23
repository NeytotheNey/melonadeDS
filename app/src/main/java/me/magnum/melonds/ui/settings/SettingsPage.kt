package me.magnum.melonds.ui.settings

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.selectable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.platform.ComposeView
import androidx.compose.ui.platform.ViewCompositionStrategy
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.fragment.app.Fragment
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TerminalDashedLine
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps

internal const val CHECK_MARK = "\u2713"
internal const val LINK_ARROW = "\u2197"

/** The look [activity] has now. */
@Composable
internal fun SettingsTheme(activity: SettingsActivity, content: @Composable () -> Unit) = TerminalTheme(activity.isDark, activity.style, content)

/** The view of a Compose settings page; Settings is the only activity with these pages. */
internal fun Fragment.settingsPageView(content: @Composable () -> Unit): ComposeView {
    val activity = requireActivity() as SettingsActivity
    return ComposeView(requireContext()).apply {
        setViewCompositionStrategy(ViewCompositionStrategy.DisposeOnViewTreeLifecycleDestroyed)
        setContent { SettingsTheme(activity, content) }
    }
}

/** The label over a group of rows of a Compose page, as TerminalGroupLabelView draws it. */
@Composable
internal fun SettingsGroupLabel(text: String) {
    Row(
        Modifier.fillMaxWidth().heightIn(min = 28.dp).padding(horizontal = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(text.terminalCaps(), Modifier.semantics { heading() }, TerminalTheme.typography.mono12.spaced(0.08f), TerminalTheme.colors.dim)
        TerminalDashedLine(Modifier.weight(1f))
    }
}

/** A row of a Compose page, as TerminalRowLayout draws it; with [selected] it is one of a group of choices, else [end] shows at its end. */
@Composable
internal fun SettingsPageRow(title: String, summary: String, onClick: () -> Unit, modifier: Modifier = Modifier, selected: Boolean? = null, end: String = TERMINAL_ARROW) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val press = if (selected != null) {
        Modifier.selectable(selected, interactionSource, indication = null, role = Role.RadioButton, onClick = onClick)
    } else {
        Modifier.clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
    }
    Row(
        modifier
            .fillMaxWidth()
            .then(if (active) Modifier.focusFill() else Modifier)
            .then(focus.modifier)
            .then(press)
            .heightIn(min = 55.dp)
            .padding(horizontal = 10.dp, vertical = 5.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val detail = if (active) colors.rowDetail else colors.dim
        Column(Modifier.weight(1f)) {
            TerminalText(title, style = typography.title, color = if (active) colors.rowTitle else colors.ink)
            TerminalText(summary, style = typography.mono12, color = detail)
        }
        // Always laid out, so the texts never rewrap when another choice is picked
        TerminalText(
            if (selected != null) CHECK_MARK else end,
            Modifier.alpha(if (selected == false) 0f else 1f).clearAndSetSemantics {},
            typography.mono16,
            if (selected != null && active) colors.rowTitle else if (selected != null) colors.ink else detail,
        )
    }
}

@Composable
private fun Modifier.focusFill(): Modifier {
    val colors = TerminalTheme.colors
    return drawBehind {
        drawRect(colors.rowFill)
        val bar = linePx(3.dp)
        drawRect(colors.rowBar, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - bar else 0f, 0f), size.copy(width = bar))
    }
}
