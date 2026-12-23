package me.magnum.melonds.ui.romdetails.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.autofill.ContentType
import androidx.compose.ui.autofill.contentType
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.component.dialog.DIALOG_PADDING
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.component.dialog.DialogPanel
import me.magnum.melonds.ui.common.component.text.DialogTextField

@Composable
fun RetroAchievementsLoginDialog(
    existingUsername: String?,
    onDismiss: () -> Unit,
    onLogin: (username: String, password: String) -> Unit,
) {
    var username by rememberSaveable(stateSaver = TextFieldValue.Saver) { mutableStateOf(TextFieldValue(existingUsername.orEmpty())) }
    var password by remember { mutableStateOf(TextFieldValue()) }

    Dialog(
        onDismissRequest = onDismiss,
        properties = DialogProperties(usePlatformDefaultWidth = false),
    ) {
        DialogPanel(
            title = stringResource(id = R.string.login_with_retro_achievements),
            modifier = Modifier.widthIn(max = 450.dp).fillMaxWidth(0.85f),
            buttons = {
                DialogButton(stringResource(id = R.string.cancel), onClick = onDismiss)
                DialogButton(stringResource(id = R.string.login), onClick = { onLogin(username.text, password.text) })
            },
        ) {
            Column(Modifier.padding(horizontal = DIALOG_PADDING), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                DialogTextField(
                    modifier = Modifier.fillMaxWidth().contentType(ContentType.Username),
                    value = username,
                    onValueChange = { username = it },
                    label = stringResource(id = R.string.username),
                )
                DialogTextField(
                    modifier = Modifier.fillMaxWidth().contentType(ContentType.Password),
                    value = password,
                    onValueChange = { password = it },
                    label = stringResource(id = R.string.password),
                    visualTransformation = PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(autoCorrectEnabled = false, keyboardType = KeyboardType.Password),
                )
            }
        }
    }
}
