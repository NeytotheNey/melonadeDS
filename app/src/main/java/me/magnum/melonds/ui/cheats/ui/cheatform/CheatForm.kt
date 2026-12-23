package me.magnum.melonds.ui.cheats.ui.cheatform

import android.app.Activity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.adaptive.currentWindowAdaptiveInfoV2
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import androidx.window.core.layout.WindowSizeClass
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.CheatSubmissionForm
import me.magnum.melonds.ui.cheats.model.CheatFormDialogState
import me.magnum.melonds.ui.common.FullScreen
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.component.dialog.BaseDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.terminal.TerminalTextField
import me.magnum.melonds.ui.theme.MelonTheme

@Composable
fun CheatFormDialog(
    state: CheatFormDialogState,
    isGbaCode: Boolean,
    onDismiss: () -> Unit,
    onSaveCheat: (CheatSubmissionForm) -> Unit,
) {
    if (state != CheatFormDialogState.Hidden) {
        val cheatFormState = rememberCheatFormState(state, isGbaCode)

        val windowSizeClass = currentWindowAdaptiveInfoV2().windowSizeClass
        val isLargeScreen = windowSizeClass.isWidthAtLeastBreakpoint(WindowSizeClass.WIDTH_DP_EXPANDED_LOWER_BOUND)
        if (isLargeScreen) {
            CheatFormPopupDialog(
                cheatFormState = cheatFormState,
                onDismiss = onDismiss,
                onSaveCheat = onSaveCheat,
            )
        } else {
            CheatFormFullscreenDialog(
                cheatFormState = cheatFormState,
                onDismiss = onDismiss,
                onSaveCheat = onSaveCheat,
            )
        }
    }
}

@Composable
private fun CheatFormPopupDialog(
    cheatFormState: CheatFormState,
    onDismiss: () -> Unit,
    onSaveCheat: (CheatSubmissionForm) -> Unit,
) {
    val validateAndSaveCheat = {
        if (cheatFormState.validateFields()) {
            val submissionForm = cheatFormState.buildSubmissionForm()
            onSaveCheat(submissionForm)
        }
    }

    BaseDialog(
        onDismiss = onDismiss,
        title = if (cheatFormState.isNewCheat) stringResource(R.string.new_cheat) else stringResource(R.string.edit_cheat),
        content = {
            CheatFormBody(
                modifier = Modifier.fillMaxWidth(),
                cheatFormState = cheatFormState,
                contentPadding = it,
                onDoneClick = validateAndSaveCheat,
            )
        },
        buttons = {
            DialogButton(
                text = stringResource(R.string.cancel),
                onClick = onDismiss,
            )
            DialogButton(
                text = stringResource(R.string.save),
                onClick = validateAndSaveCheat,
            )
        }
    )
}

@Composable
private fun CheatFormFullscreenDialog(
    cheatFormState: CheatFormState,
    onDismiss: () -> Unit,
    onSaveCheat: (CheatSubmissionForm) -> Unit,
) {
    val validateAndSaveCheat = {
        if (cheatFormState.validateFields()) {
            val submissionForm = cheatFormState.buildSubmissionForm()
            onSaveCheat(submissionForm)
        }
    }

    val isSystemInDarkMode = isSystemInDarkTheme()
    val context = LocalContext.current
    val view = LocalView.current
    val insetsController = remember(context, view) {
        val window = (context as Activity).window
        WindowCompat.getInsetsController(window, view)
    }

    DisposableEffect(Unit) {
        val originalState = insetsController.isAppearanceLightStatusBars
        insetsController.isAppearanceLightStatusBars = !isSystemInDarkMode

        onDispose {
            insetsController.isAppearanceLightStatusBars = originalState
        }
    }

    FullScreen(onDismiss) {
        CheatFormPage(cheatFormState, onDismiss, validateAndSaveCheat)
    }
}

@Composable
internal fun CheatFormPage(cheatFormState: CheatFormState, onDismiss: () -> Unit, onSave: () -> Unit) {
    TerminalPage(
        title = if (cheatFormState.isNewCheat) stringResource(R.string.new_cheat) else stringResource(R.string.edit_cheat),
        onBack = onDismiss,
        actions = { TerminalPageAction(stringResource(R.string.save), onSave) },
    ) { padding ->
        CheatFormBody(
            modifier = Modifier.verticalScroll(rememberScrollState()).padding(top = 8.dp),
            cheatFormState = cheatFormState,
            contentPadding = padding,
            onDoneClick = onSave,
        )
    }
}

@Composable
private fun CheatFormBody(
    modifier: Modifier,
    cheatFormState: CheatFormState,
    contentPadding: PaddingValues,
    onDoneClick: () -> Unit,
) {
    val focusRequester = remember { FocusRequester() }

    Column(
        modifier = modifier.padding(contentPadding),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        TerminalTextField(
            label = stringResource(R.string.cheat_name),
            value = cheatFormState.cheatName,
            onValueChange = {
                cheatFormState.cheatName = it
                if (cheatFormState.cheatNameFieldError != null) {
                    cheatFormState.validateCheatNameField()
                }
            },
            modifier = Modifier.focusRequester(focusRequester),
            error = cheatFormState.cheatNameFieldError?.let { stringResource(R.string.error_name_cannot_be_empty) },
            singleLine = true,
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Next),
        )
        TerminalTextField(
            label = stringResource(R.string.description),
            value = cheatFormState.cheatDescription,
            onValueChange = { cheatFormState.cheatDescription = it },
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Next),
        )
        TerminalTextField(
            label = stringResource(R.string.cheat_code),
            value = cheatFormState.cheatCode,
            onValueChange = {
                cheatFormState.cheatCode = cheatFormState.formatCode(it)
                if (cheatFormState.cheatCodeFieldError != null) {
                    cheatFormState.validateCheatCodeField()
                }
            },
            error = when (cheatFormState.cheatCodeFieldError) {
                CheatFormState.Companion.FieldError.CANNOT_BE_EMPTY -> stringResource(R.string.error_code_cannot_be_empty)
                CheatFormState.Companion.FieldError.INVALID_FORMAT -> stringResource(if (cheatFormState.isGbaCode) R.string.error_gba_code_invalid_format else R.string.error_code_invalid_format)
                null -> null
            },
            supporting = if (cheatFormState.isGbaCode) stringResource(R.string.gba_cheat_code_one_per_line) else null,
            minLines = 4,
            // The GBA form takes one code per line, and a multi-line field gets an Enter key only with the default action
            keyboardOptions = KeyboardOptions(
                capitalization = KeyboardCapitalization.Characters,
                autoCorrectEnabled = false,
                imeAction = if (cheatFormState.isGbaCode) ImeAction.Default else ImeAction.Done,
            ),
            keyboardActions = if (cheatFormState.isGbaCode) KeyboardActions.Default else KeyboardActions(onDone = { onDoneClick() }),
        )
    }

    LaunchedEffect(Unit) {
        focusRequester.requestFocus()
    }
}

@MelonPreviewSet
@Composable
private fun PreviewCheatForm() {
    MelonTheme {
        CheatFormBody(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(16.dp),
            cheatFormState = CheatFormState(isNewCheat = true, isGbaCode = false),
            onDoneClick = { },
        )
    }
}
