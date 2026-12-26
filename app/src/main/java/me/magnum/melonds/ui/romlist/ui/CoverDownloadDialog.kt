package me.magnum.melonds.ui.romlist.ui

import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Preview
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme

/** Asks whether to download covers; keys start on No, so that a stray press allows nothing. */
@Composable
internal fun CoverDownloadDialog(onAnswer: (isYes: Boolean) -> Unit, onDismiss: () -> Unit) {
    TerminalDialog(
        title = stringResource(R.string.download_covers_question),
        actions = listOf(DialogAction(stringResource(R.string.yes)) { onAnswer(true) }, DialogAction(stringResource(R.string.no)) { onAnswer(false) }),
        onDismissRequest = onDismiss,
        initialFocus = 1,
    ) {
        TerminalText(stringResource(R.string.download_covers_question_message))
    }
}

@Preview
@Composable
private fun PreviewCoverDownloadDialog() {
    LibraryPreviewTheme {
        CoverDownloadDialog(onAnswer = {}, onDismiss = {})
    }
}
