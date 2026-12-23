package me.magnum.melonds.ui.common.preference

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.selection.selectable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.DetachedDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.component.dialog.DialogPanel
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalSelector
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme

private const val CHECK_MARK = "\u2713"

/** A row with its value between two arrows that step it, also with left and right; a tap on the row lists all [items]. */
@Composable
fun SingleChoiceItem(
    name: String,
    value: String,
    items: List<String>,
    selectedItemIndex: Int,
    onItemSelected: (Int) -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    horizontalPadding: Dp = SETTING_ROW_PADDING,
) {
    var isDialogShown by remember { mutableStateOf(false) }
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val step = { direction: Int -> steppedIndex(selectedItemIndex, direction, items.size)?.let(onItemSelected) }
    val press = focus.modifier
        .stepKeys(enabled, onRelease = {}) { step(it) }
        .clickable(interactionSource, indication = null, enabled = enabled, role = Role.Button) { isDialogShown = true }
        .semantics { stateDescription = value }
    SettingRow(name, null, active, modifier.then(press), enabled, horizontalPadding, isControlWide = true) {
        TerminalSelector(name, value, onPrevious = { step(-1) }, onNext = { step(1) }, focused = active, enabled = enabled)
    }

    if (isDialogShown) {
        SingleChoiceDialog(
            title = name,
            items = items,
            selectedItemIndex = selectedItemIndex,
            onOptionSelected = onItemSelected,
            onDismissRequest = { isDialogShown = false },
        )
    }
}

/** The index [direction] away from [index] in a list of [count], the first one if nothing is picked, or null past the ends. */
internal fun steppedIndex(index: Int, direction: Int, count: Int): Int? {
    val stepped = if (index < 0) 0 else index + direction
    return stepped.takeIf { it in 0 until count }
}

/** Left and right call [onStep] with -1 or 1, turned around in right-to-left layouts, and [onRelease] once the key is let go. */
@Composable
internal fun Modifier.stepKeys(enabled: Boolean, onRelease: () -> Unit, onStep: (Int) -> Unit): Modifier {
    val isRtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    if (!enabled) return this
    return onKeyEvent { event ->
        val direction = when (event.key) {
            Key.DirectionLeft -> if (isRtl) 1 else -1
            Key.DirectionRight -> if (isRtl) -1 else 1
            Key.Minus -> -1
            Key.Plus -> 1
            else -> return@onKeyEvent false
        }
        if (event.type == KeyEventType.KeyDown) onStep(direction) else onRelease()
        true
    }
}

@Composable
private fun SingleChoiceDialog(
    title: String,
    items: List<String>,
    selectedItemIndex: Int,
    onOptionSelected: (index: Int) -> Unit,
    onDismissRequest: () -> Unit,
) {
    DetachedDialog(onDismissRequest = onDismissRequest) {
        DialogPanel(
            title = title,
            modifier = Modifier.safeDrawingPadding(),
            isScrollable = false,
            buttons = { DialogButton(text = stringResource(id = R.string.cancel), onClick = onDismissRequest) },
        ) {
            ChoiceList(items, selectedItemIndex) {
                onOptionSelected(it)
                onDismissRequest()
            }
        }
    }
}

/** [items] as rows, the one at [selectedItemIndex] with a check mark and the focus of keys. */
@Composable
internal fun ChoiceList(items: List<String>, selectedItemIndex: Int, onPick: (Int) -> Unit) {
    val firstIndex = selectedItemIndex.coerceIn(0, items.lastIndex.coerceAtLeast(0))
    val focusRequester = remember { FocusRequester() }
    val listState = rememberLazyListState(initialFirstVisibleItemIndex = firstIndex)
    val inputMode = LocalInputModeManager.current.inputMode
    LaunchedEffect(inputMode) {
        // The list has its rows only after the first layout
        withFrameNanos { }
        if (inputMode == InputMode.Keyboard && listState.layoutInfo.visibleItemsInfo.any { it.index == firstIndex }) focusRequester.requestFocus()
    }
    LazyColumn(state = listState) {
        itemsIndexed(items) { index, item ->
            val rowModifier = if (index == firstIndex) Modifier.focusRequester(focusRequester) else Modifier
            ChoiceRow(item, index == selectedItemIndex, rowModifier) { onPick(index) }
        }
    }
}

@Composable
private fun ChoiceRow(text: String, isSelected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val active = focus.showsRing || pressed
    val press = focus.modifier.selectable(isSelected, interactionSource, indication = null, role = Role.RadioButton, onClick = onClick)
    SettingRow(text, null, active, modifier.then(press)) {
        // Always laid out, so every row wraps its text at the same place
        val mark = Modifier.alpha(if (isSelected) 1f else 0f).clearAndSetSemantics {}
        TerminalText(CHECK_MARK, mark, TerminalTheme.typography.mono16, if (active) TerminalTheme.colors.rowTitle else TerminalTheme.colors.ink)
    }
}
