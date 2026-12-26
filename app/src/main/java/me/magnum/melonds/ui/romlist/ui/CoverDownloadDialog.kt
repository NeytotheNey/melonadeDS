package me.magnum.melonds.ui.romlist.ui

import android.os.SystemClock
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Preview
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme

private const val OPENING_MS = 1000L

/** Asks whether to download covers; keys start on No, and what comes in the first second is ignored, as this opens by itself and a stray press would answer for good. */
@Composable
internal fun CoverDownloadDialog(onAnswer: (isYes: Boolean) -> Unit, onDismiss: () -> Unit) {
    val openedAt = remember { SystemClock.uptimeMillis() }
    val unlessOpening = { action: () -> Unit -> if (SystemClock.uptimeMillis() - openedAt >= OPENING_MS) action() }
    TerminalDialog(
        title = stringResource(R.string.download_covers_question),
        actions = listOf(DialogAction(stringResource(R.string.yes)) { unlessOpening { onAnswer(true) } }, DialogAction(stringResource(R.string.no)) { unlessOpening { onAnswer(false) } }),
        onDismissRequest = { unlessOpening(onDismiss) },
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
