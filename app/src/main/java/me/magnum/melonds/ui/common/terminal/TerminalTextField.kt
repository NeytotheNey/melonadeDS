package me.magnum.melonds.ui.common.terminal

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.LocalTextSelectionColors
import androidx.compose.foundation.text.selection.TextSelectionColors
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.error
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp

/** A box to type in under its [label], and below it the [error], or [supporting] text while there is none; [isError] alone only colors it. */
@Composable
fun TerminalTextField(
    label: String?,
    value: TextFieldValue,
    onValueChange: (TextFieldValue) -> Unit,
    modifier: Modifier = Modifier,
    error: String? = null,
    supporting: String? = null,
    singleLine: Boolean = false,
    minLines: Int = 1,
    keyboardOptions: KeyboardOptions = KeyboardOptions.Default,
    keyboardActions: KeyboardActions = KeyboardActions.Default,
    isError: Boolean = error != null,
    visualTransformation: VisualTransformation = VisualTransformation.None,
) {
    val colors = TerminalTheme.colors
    val typography = TerminalTheme.typography
    var isFocused by remember { mutableStateOf(false) }
    val edge = if (isError) colors.danger else if (isFocused) colors.rowBar else colors.segmentLine
    val note = error ?: supporting
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        // The field itself says its name to screen readers
        if (label != null) TerminalText(label.terminalCaps(), Modifier.clearAndSetSemantics {}, typography.mono12.spaced(0.08f), if (isError) colors.danger else colors.dim)
        CompositionLocalProvider(LocalTextSelectionColors provides TextSelectionColors(colors.selected, colors.accent.copy(alpha = 0.4f))) {
            BasicTextField(
                value = value,
                onValueChange = onValueChange,
                modifier = modifier
                    .fillMaxWidth()
                    .onFocusChanged { isFocused = it.isFocused }
                    .semantics {
                        if (label != null) contentDescription = label
                        if (isError) error(error.orEmpty())
                    },
                textStyle = typography.mono14.copy(color = colors.ink),
                cursorBrush = SolidColor(colors.selected),
                singleLine = singleLine,
                minLines = minLines,
                keyboardOptions = keyboardOptions,
                keyboardActions = keyboardActions,
                visualTransformation = visualTransformation,
                decorationBox = { field ->
                    Box(
                        Modifier
                            .terminalBox(border = edge, borderWidth = if (isFocused) FOCUS_WIDTH else 1.dp)
                            .heightIn(min = CONTROL_HEIGHT)
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        contentAlignment = Alignment.CenterStart,
                    ) { field() }
                },
            )
        }
        if (note != null) TerminalText(note, style = typography.mono12, color = if (error != null) colors.danger else colors.dim)
    }
}
