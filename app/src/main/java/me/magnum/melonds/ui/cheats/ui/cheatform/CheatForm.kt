package me.magnum.melonds.ui.cheats.ui.cheatform

import android.app.Activity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.LocalTextSelectionColors
import androidx.compose.foundation.text.selection.TextSelectionColors
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LocalTextStyle
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.adaptive.currentWindowAdaptiveInfoV2
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.vector.rememberVectorPainter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import androidx.window.core.layout.WindowSizeClass
import me.magnum.melonds.R
import me.magnum.melonds.ui.cheats.model.CheatFormDialogState
import me.magnum.melonds.domain.model.CheatSubmissionForm
import me.magnum.melonds.ui.common.FullScreen
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.dialog.BaseDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.component.text.OutlinedTextFieldWithError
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

@OptIn(ExperimentalMaterial3Api::class)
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
        Scaffold(
            modifier = Modifier.fillMaxSize(),
            topBar = {
                TopAppBar(
                    title = {
                        val title = if (cheatFormState.isNewCheat) stringResource(R.string.new_cheat) else stringResource(R.string.edit_cheat)
                        Text(title)
                    },
                    navigationIcon = {
                        IconButton(onClick = onDismiss) {
                            Icon(
                                painter = rememberVectorPainter(Icons.Default.Close),
                                contentDescription = stringResource(R.string.cancel),
                            )
                        }
                    },
                    actions = {
                        TextButton(
                            onClick = validateAndSaveCheat,
                            shape = MaterialTheme.shapes.small,
                        ) {
                            Text(
                                text = stringResource(R.string.save).uppercase(),
                                color = MaterialTheme.colorScheme.primary,
                            )
                        }
                    },
                    windowInsets = WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Top),
                )
            },
            containerColor = MaterialTheme.colorScheme.surface,
            contentWindowInsets = WindowInsets.safeDrawing,
        ) { padding ->
            CheatFormBody(
                modifier = Modifier.consumeWindowInsets(padding).verticalScroll(rememberScrollState()),
                cheatFormState = cheatFormState,
                contentPadding = PaddingValues(
                    start = padding.calculateStartPadding(LocalLayoutDirection.current) + 16.dp,
                    top = padding.calculateTopPadding() + 16.dp,
                    end = padding.calculateEndPadding(LocalLayoutDirection.current) + 16.dp,
                    bottom = padding.calculateBottomPadding() + 16.dp
                ),
                onDoneClick = validateAndSaveCheat,
            )
        }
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
        CompositionLocalProvider(
            LocalTextSelectionColors provides TextSelectionColors(
                handleColor = MaterialTheme.colorScheme.primary,
                backgroundColor = LocalTextSelectionColors.current.backgroundColor,
            )
        ) {
            OutlinedTextFieldWithError(
                modifier = Modifier
                    .fillMaxWidth()
                    .focusRequester(focusRequester),
                value = cheatFormState.cheatName,
                onValueChange = {
                    cheatFormState.cheatName = it
                    if (cheatFormState.cheatNameFieldError != null) {
                        cheatFormState.validateCheatNameField()
                    }
                },
                isError = cheatFormState.cheatNameFieldError != null,
                label = { Text(stringResource(R.string.cheat_name)) },
                error = {
                    Text(stringResource(R.string.error_name_cannot_be_empty))
                },
                keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Next),
                singleLine = true,
            )
            OutlinedTextField(
                modifier = Modifier.fillMaxWidth(),
                value = cheatFormState.cheatDescription,
                onValueChange = { cheatFormState.cheatDescription = it },
                label = { Text(stringResource(R.string.description)) },
                keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Next),
            )
            OutlinedTextFieldWithError(
                modifier = Modifier.fillMaxWidth(),
                value = cheatFormState.cheatCode,
                textStyle = LocalTextStyle.current.copy(fontFamily = FontFamily.Monospace),
                isError = cheatFormState.cheatCodeFieldError != null,
                onValueChange = {
                    cheatFormState.cheatCode = cheatFormState.formatCode(it)
                    if (cheatFormState.cheatCodeFieldError != null) {
                        cheatFormState.validateCheatCodeField()
                    }
                },
                label = { Text(stringResource(R.string.cheat_code)) },
                supportingText = if (cheatFormState.isGbaCode) {
                    { Text(stringResource(R.string.gba_cheat_code_one_per_line)) }
                } else {
                    null
                },
                error = {
                    when (cheatFormState.cheatCodeFieldError) {
                        CheatFormState.Companion.FieldError.CANNOT_BE_EMPTY -> Text(stringResource(R.string.error_code_cannot_be_empty))
                        CheatFormState.Companion.FieldError.INVALID_FORMAT -> {
                            val error = if (cheatFormState.isGbaCode) R.string.error_gba_code_invalid_format else R.string.error_code_invalid_format
                            Text(stringResource(error))
                        }
                        else -> Unit
                    }
                },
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