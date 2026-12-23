package me.magnum.melonds.ui.common.preference

import androidx.compose.foundation.focusable
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.disabled
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import kotlin.math.roundToInt

// Taller than the bar, so a finger finds it
private val TOUCH_HEIGHT = 32.dp

// Within this from either end of the bar the value is the end's
private val REACH = 8.dp
private const val DISABLED_CONTROL_ALPHA = 0.4f

// Left and right go through the range in this many presses
private const val KEY_PRESSES = 20

/** A slider for whole numbers in [range]; [onValueChange] gets the value when a drag ends or a key is let go. */
@Composable
fun SeekBarItem(
    name: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    enabled: Boolean = true,
    onValueChange: (Float) -> Unit,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
) {
    val steps = (range.endInclusive - range.start).roundToInt()
    SliderRow(
        name = name,
        step = (value - range.start).roundToInt(),
        steps = steps,
        valueText = { (range.start + it).roundToInt().toString() },
        onStepChange = { onValueChange(range.start + it) },
        enabled = enabled,
        horizontalPadding = horizontalPadding,
        keyStep = (steps / KEY_PRESSES).coerceAtLeast(1),
    )
}

/** A row with a bar of cells for [step] of [steps] under its [valueText]; [onStepChange] gets a new step when a drag ends or a key is let go. */
@Composable
internal fun SliderRow(
    name: String,
    step: Int,
    steps: Int,
    valueText: (step: Int) -> String,
    onStepChange: (step: Int) -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
    keyStep: Int = 1,
) {
    // The position while it moves, which the caller hears of at the end
    var position by remember(step, steps) { mutableIntStateOf(step.coerceIn(0, steps.coerceAtLeast(0))) }
    val focus = rememberPixelFocus()
    val shownText = valueText(position)
    val commit = { if (position != step) onStepChange(position) }
    val keys = focus.modifier
        .stepKeys(enabled, onRelease = commit) { position = (position + it * keyStep).coerceIn(0, steps) }
        .focusable(enabled)
        .semantics(mergeDescendants = true) {
            stateDescription = shownText
            progressBarRangeInfo = ProgressBarRangeInfo(position.toFloat(), 0f..steps.toFloat(), (steps - 1).coerceAtLeast(0))
            if (enabled) {
                setProgress { target ->
                    val newStep = target.roundToInt().coerceIn(0, steps)
                    val isChanged = newStep != position
                    position = newStep
                    commit()
                    isChanged
                }
            } else {
                disabled()
            }
        }
    SettingRow(name, null, focus.showsRing, modifier.then(keys), enabled, horizontalPadding, isControlWide = true) {
        Column(if (enabled) Modifier else Modifier.alpha(DISABLED_CONTROL_ALPHA)) {
            val typography = TerminalTheme.typography
            TerminalText(shownText, Modifier.fillMaxWidth().clearAndSetSemantics {}, typography.mono13, TerminalTheme.colors.ink, maxLines = 1, textAlign = TextAlign.End)
            CellSlider(position, steps, enabled, onMove = { position = it }, onMoved = commit)
        }
    }
}

@Composable
private fun CellSlider(position: Int, steps: Int, enabled: Boolean, onMove: (Int) -> Unit, onMoved: () -> Unit) {
    val density = LocalDensity.current
    val isRtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    val move by rememberUpdatedState(onMove)
    val moved by rememberUpdatedState(onMoved)
    var width by remember { mutableIntStateOf(0) }
    var touchX by remember { mutableFloatStateOf(0f) }
    val moveTo = { x: Float ->
        touchX = x
        move(sliderStepAt(if (isRtl) width - x else x, width, with(density) { REACH.toPx() }, steps))
    }
    val currentMoveTo by rememberUpdatedState(moveTo)
    val touch = if (enabled) {
        Modifier
            .pointerInput(Unit) {
                detectTapGestures {
                    currentMoveTo(it.x)
                    moved()
                }
            }
            .draggable(
                state = rememberDraggableState { currentMoveTo(touchX + it) },
                orientation = Orientation.Horizontal,
                onDragStarted = { currentMoveTo(it.x) },
                onDragStopped = { moved() },
            )
    } else {
        Modifier
    }
    Box(Modifier.fillMaxWidth().height(TOUCH_HEIGHT).onSizeChanged { width = it.width }.then(touch), contentAlignment = Alignment.Center) {
        CellBar(position, steps, TerminalTheme.colors.selected)
    }
}

/** The step of [steps] nearest to [x] on a bar [width] wide, whose ends reach [reach] into it. */
internal fun sliderStepAt(x: Float, width: Int, reach: Float, steps: Int): Int {
    val fraction = (x - reach) / (width - 2 * reach).coerceAtLeast(1f)
    return (fraction.coerceIn(0f, 1f) * steps).roundToInt()
}
