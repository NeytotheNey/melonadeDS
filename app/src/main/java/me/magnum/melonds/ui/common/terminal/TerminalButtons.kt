package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp

private const val DISABLED_ALPHA = 0.4f
internal val CONTROL_HEIGHT = 44.dp
private val FOCUS_WIDTH = 2.dp
private val FOCUS_INSET = 4.dp

internal fun Modifier.fadedUnless(enabled: Boolean): Modifier = if (enabled) this else alpha(DISABLED_ALPHA)

/** A control's fill, box and text color in one state. */
internal class ControlLook(val fill: Color, val border: Color, val ink: Color)

/** Draws [look], and while [focused] a thick frame in [focusColor], at the edge of a clear box and a little inside a filled one. */
internal fun Modifier.controlBox(look: ControlLook, focused: Boolean, focusColor: Color, shape: TerminalCutShape = TerminalCutShape.None): Modifier {
    val box = terminalBox(look.fill, look.border, shape)
    if (!focused) return box
    val filled = look.fill.alpha == 1f
    return box.terminalBox(border = if (filled) look.ink else focusColor, shape = shape, borderWidth = FOCUS_WIDTH, borderInset = if (filled) FOCUS_INSET else 0.dp)
}

/** A 1px box with [text] in capitals; [trailing] is drawn dim at the end, or bright beside the text in the [compact] size of tabs. */
@Composable
fun TerminalBoxButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    trailing: String? = null,
    focused: Boolean = false,
    enabled: Boolean = true,
    compact: Boolean = false,
    danger: Boolean = false,
) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focused || pressed
    val ink = when {
        active -> colors.rowTitle
        danger -> colors.danger
        compact -> colors.segmentText
        else -> colors.ink
    }
    val look = ControlLook(
        fill = if (pressed && colors.dark) colors.pressed else if (active) colors.rowFill else Color.Transparent,
        border = if (active) colors.rowBar else if (compact) colors.segmentLine else colors.line,
        ink = ink,
    )
    val typography = TerminalTheme.typography
    val style = if (compact) typography.mono13.spaced() else typography.mono14.spaced(0.08f)
    Row(
        modifier
            .fadedUnless(enabled)
            .terminalBox(look.fill, look.border, borderWidth = if (active) FOCUS_WIDTH else 1.dp)
            .clickable(interactionSource, indication = null, enabled = enabled, role = Role.Button, onClick = onClick)
            .heightIn(min = if (compact) CONTROL_HEIGHT else 60.dp)
            .padding(horizontal = if (compact) 14.dp else 18.dp, vertical = 6.dp),
        horizontalArrangement = if (compact) Arrangement.spacedBy(10.dp, Alignment.CenterHorizontally) else Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(text.terminalCaps(), Modifier.weight(1f, fill = false), style, ink, maxLines = 1)
        if (trailing != null) {
            val trailingColor = if (active) colors.rowDetail else if (compact) colors.ink else colors.dim
            // A screen reader would read the arrow as a quotation mark
            val silent = if (trailing == TERMINAL_ARROW) Modifier.clearAndSetSemantics {} else Modifier
            TerminalText(trailing.terminalCaps(), if (compact) silent else silent.padding(start = 10.dp), style, trailingColor, maxLines = 1)
        }
    }
}

/** The arrow for [TerminalBoxButton]'s trailing text. */
const val TERMINAL_ARROW = "\u203A"
internal const val TERMINAL_ARROW_BACK = "\u2039"

private const val CUT_SHARE = 0.3f
private const val HATCH_SHARE = 0.34f

/** The big filled button with two cut corners and a hatch band that stands still; the letters shrink to fit, and [chip] names a controller button. */
@Composable
fun ResumeButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    chip: String? = null,
    focused: Boolean = false,
    size: Dp = 132.dp,
    cut: Dp = size * CUT_SHARE,
) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val shape = TerminalCutShape(cut, cut)
    val fill = if (!pressed) colors.resumeFill else if (colors.dark) colors.ink else colors.accent
    val ink = if (pressed) colors.onAccent else colors.resumeInk
    val hatch = if (pressed) colors.onAccent.copy(alpha = 0.2f) else colors.resumeHatch
    Row(
        modifier
            .terminalBox(fill, shape = shape)
            .hatchBand(hatch, HATCH_SHARE, shape)
            .then(if (focused) Modifier.terminalBox(border = ink, shape = shape, borderWidth = 3.dp, borderInset = FOCUS_INSET) else Modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .padding(horizontal = cut, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            TerminalBigText(text.terminalCaps(), size, color = ink, spacing = 5.dp)
        }
        if (chip != null) {
            TerminalText(
                chip.terminalCaps(),
                Modifier.padding(start = 12.dp).terminalBox(ink).padding(horizontal = 11.dp, vertical = 6.dp),
                TerminalTheme.typography.mono13.spaced(0.08f),
                fill,
                maxLines = 1,
            )
        }
    }
}

/** The button that starts a game, with one cut corner, in the game's [tint]: a frame in the dark theme, black with tinted letters in the light one. */
@Composable
fun PlayButton(
    text: String,
    tint: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    focused: Boolean = false,
    enabled: Boolean = true,
    size: Dp = 186.dp,
    cut: Dp = size * CUT_SHARE,
) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val shape = TerminalCutShape(cut)
    val look = when {
        pressed && colors.dark -> ControlLook(colors.ink, colors.ink, colors.onAccent)
        pressed -> ControlLook(colors.ground, colors.ink, colors.ink)
        focused -> ControlLook(tint, tint, colors.onAccent)
        colors.dark -> ControlLook(colors.ground, tint, tint)
        else -> ControlLook(colors.ink, colors.ink, tint)
    }
    Box(
        modifier
            .fadedUnless(enabled)
            .terminalBox(look.fill, look.border, shape, FOCUS_WIDTH)
            .then(if (focused) Modifier.terminalBox(border = look.ink, shape = shape, borderWidth = 3.dp, borderInset = FOCUS_INSET) else Modifier)
            .clickable(interactionSource, indication = null, enabled = enabled, role = Role.Button, onClick = onClick)
            .padding(horizontal = 24.dp, vertical = 12.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        TerminalBigText(text.terminalCaps(), size, color = look.ink, spacing = 4.dp)
    }
}

private val HATCH_LINE = 5.dp
private val HATCH_STEP = 18.dp

/** Diagonal lines over the last [share] of the width, inside [shape]. */
private fun Modifier.hatchBand(color: Color, share: Float, shape: TerminalCutShape): Modifier = drawWithCache {
    val outline = shape.path(size, this, layoutDirection)
    val band = size.width * share
    val left = if (layoutDirection == LayoutDirection.Rtl) 0f else size.width - band
    // Lines at 45 degrees are a square root of two further apart along the edge than across
    val step = HATCH_STEP.toPx() * SQRT_2
    onDrawBehind {
        clipPath(outline) {
            clipRect(left = left, right = left + band) {
                var x = left
                while (x < left + band + size.height) {
                    drawLine(color, Offset(x, 0f), Offset(x - size.height, size.height), HATCH_LINE.toPx())
                    x += step
                }
            }
        }
    }
}
