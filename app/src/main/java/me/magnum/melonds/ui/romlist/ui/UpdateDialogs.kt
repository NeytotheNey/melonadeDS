package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import dev.jeziellago.compose.markdowntext.MarkdownText
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.DownloadProgress
import me.magnum.melonds.domain.model.Version
import me.magnum.melonds.domain.model.appupdate.AppUpdate
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.TERMINAL_MONO_FONT
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme

@Composable
fun ProdUpdateAvailableDialog(
    update: AppUpdate,
    onUpdate: () -> Unit,
    onSkip: () -> Unit,
    onDismiss: () -> Unit,
) {
    TerminalDialog(
        title = stringResource(R.string.update_available, getReadableVersionString(update.newVersion)),
        actions = listOf(
            DialogAction(stringResource(R.string.update), onUpdate),
            DialogAction(stringResource(R.string.skip_update), onSkip),
            DialogAction(stringResource(R.string.cancel), onDismiss),
        ),
        onDismissRequest = onDismiss,
    ) {
        MarkdownText(
            markdown = update.description,
            style = TerminalTheme.typography.mono14.copy(color = TerminalTheme.colors.text),
            fontResource = TERMINAL_MONO_FONT,
        )
    }
}

@Composable
fun NightlyUpdateDialog(
    onUpdate: () -> Unit,
    onDismiss: () -> Unit,
) {
    TerminalDialog(
        title = stringResource(R.string.nightly_update_available),
        actions = listOf(DialogAction(stringResource(R.string.update), onUpdate), DialogAction(stringResource(R.string.remind_later_update), onDismiss)),
        onDismissRequest = onDismiss,
    ) {
        TerminalText(stringResource(R.string.nightly_update_available_message))
    }
}

private const val PROGRESS_CELLS = 24

@Composable
fun DownloadProgressDialog(
    downloadProgress: DownloadProgress.DownloadUpdate,
    onMoveToBackground: () -> Unit,
) {
    val downloadedMb = downloadProgress.downloadedBytes.toDouble() / 1024 / 1024
    val totalMb = downloadProgress.totalSize.toDouble() / 1024 / 1024

    TerminalDialog(
        title = stringResource(R.string.downloading_update),
        actions = listOf(DialogAction(stringResource(R.string.move_to_background), onMoveToBackground)),
        onDismissRequest = { /* Non-dismissable */ },
    ) {
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            // Empty until the size is known
            val lit = if (downloadProgress.totalSize > 0) (downloadProgress.downloadedBytes * PROGRESS_CELLS / downloadProgress.totalSize).toInt() else 0
            CellBar(lit, PROGRESS_CELLS, TerminalTheme.colors.selected)
            TerminalText(stringResource(R.string.download_progress_sizes, downloadedMb, totalMb), color = TerminalTheme.colors.dim)
        }
    }
}

@Composable
private fun getReadableVersionString(version: Version): String {
    val typeString = when (version.type) {
        Version.ReleaseType.ALPHA -> stringResource(R.string.version_alpha)
        Version.ReleaseType.BETA -> stringResource(R.string.version_beta)
        Version.ReleaseType.FINAL -> ""
        Version.ReleaseType.NIGHTLY -> return stringResource(R.string.version_nightly)
    }
    return "$typeString${if (typeString.isEmpty()) "" else " "}${version.major}.${version.minor}.${version.patch}"
}

@Preview
@Composable
private fun PreviewNightlyUpdateDialog() {
    LibraryPreviewTheme {
        NightlyUpdateDialog(
            onUpdate = {},
            onDismiss = {},
        )
    }
}

@Preview
@Composable
private fun PreviewDownloadProgressDialog() {
    LibraryPreviewTheme {
        DownloadProgressDialog(
            downloadProgress = DownloadProgress.DownloadUpdate(
                totalSize = 50_000_000L,
                downloadedBytes = 25_000_000L,
            ),
            onMoveToBackground = {},
        )
    }
}
