package me.magnum.melonds.ui.common.component.text

import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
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
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.semantics.error
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import me.magnum.melonds.ui.common.terminal.CONTROL_HEIGHT
import me.magnum.melonds.ui.common.terminal.FOCUS_WIDTH
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps

/** A text field in a 1px box, thicker with the focus and red with [isError], under its [label]. */
@Composable
internal fun DialogTextField(
    value: TextFieldValue,
    onValueChange: (TextFieldValue) -> Unit,
    modifier: Modifier = Modifier,
    label: String? = null,
    isError: Boolean = false,
    singleLine: Boolean = false,
    keyboardOptions: KeyboardOptions = KeyboardOptions.Default,
    keyboardActions: KeyboardActions = KeyboardActions.Default,
    visualTransformation: VisualTransformation = VisualTransformation.None,
) {
    val interactionSource = remember { MutableInteractionSource() }
    FieldColors {
        BasicTextField(
            value = value,
            onValueChange = onValueChange,
            modifier = if (isError) modifier.semantics { error("") } else modifier,
            textStyle = fieldTextStyle(),
            singleLine = singleLine,
            keyboardOptions = keyboardOptions,
            keyboardActions = keyboardActions,
            visualTransformation = visualTransformation,
            interactionSource = interactionSource,
            cursorBrush = SolidColor(TerminalTheme.colors.rowBar),
            decorationBox = { FieldFrame(label, isError, interactionSource, it) },
        )
    }
}

@Composable
private fun fieldTextStyle(): TextStyle = TerminalTheme.typography.mono14.copy(color = TerminalTheme.colors.ink)

@Composable
private fun FieldColors(content: @Composable () -> Unit) {
    val mark = TerminalTheme.colors.rowBar
    CompositionLocalProvider(LocalTextSelectionColors provides TextSelectionColors(handleColor = mark, backgroundColor = mark.copy(alpha = 0.35f)), content = content)
}

@Composable
private fun FieldFrame(label: String?, isError: Boolean, interactionSource: MutableInteractionSource, field: @Composable () -> Unit) {
    val colors = TerminalTheme.colors
    val isFocused by interactionSource.collectIsFocusedAsState()
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        if (label != null) TerminalText(label.terminalCaps(), style = TerminalTheme.typography.mono12.spaced(), color = if (isError) colors.danger else colors.dim, maxLines = 1)
        val line = if (isError) colors.danger else if (isFocused) colors.rowBar else colors.segmentLine
        Box(
            Modifier
                .terminalBox(border = line, borderWidth = if (isFocused) FOCUS_WIDTH else 1.dp)
                .fillMaxWidth()
                .heightIn(min = CONTROL_HEIGHT)
                .padding(horizontal = 12.dp, vertical = 10.dp),
            contentAlignment = Alignment.CenterStart,
        ) {
            field()
        }
    }
}
