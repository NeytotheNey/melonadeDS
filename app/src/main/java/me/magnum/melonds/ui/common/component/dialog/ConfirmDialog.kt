package me.magnum.melonds.ui.common.component.dialog

import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.terminal.TerminalText

/** Asks before [onConfirm] does something that can't be taken back; the focus of keys starts on Cancel, and the caller hides the dialog. */
@Composable
internal fun ConfirmDialog(title: String, text: String, confirmText: String, onConfirm: () -> Unit, onDismiss: () -> Unit) {
    Dialog(onDismissRequest = onDismiss) {
        DialogPanel(
            title = title,
            modifier = Modifier.widthIn(max = 480.dp),
            buttons = {
                DialogButton(stringResource(R.string.cancel), Modifier.focusRequester(rememberKeyFocusRequester()), onClick = onDismiss)
                DialogButton(confirmText, onClick = onConfirm)
            },
        ) {
            TerminalText(text, Modifier.padding(horizontal = DIALOG_PADDING))
        }
    }
}
