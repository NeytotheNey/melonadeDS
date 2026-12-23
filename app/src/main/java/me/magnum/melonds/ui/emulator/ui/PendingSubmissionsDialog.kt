package me.magnum.melonds.ui.emulator.ui

import androidx.annotation.PluralsRes
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.component.dialog.BaseDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.emulator.component.RetroAchievementsSubmissionHandler
import me.magnum.melonds.ui.theme.MelonTheme
import kotlin.time.Duration.Companion.seconds

@Composable
fun PendingSubmissionsDialog(
    pendingSubmissionsSummaryFlow: Flow<RetroAchievementsSubmissionHandler.PendingSubmissionsSummary>,
    onExit: () -> Unit,
    onCancel: () -> Unit,
) {
    val pendingSubmissionsSummary by pendingSubmissionsSummaryFlow.collectAsStateWithLifecycle(null)
    val initialPendingSubmissionsSummary = remember(pendingSubmissionsSummary != null) { pendingSubmissionsSummary }
    var isExiting by remember { mutableStateOf(false) }

    LaunchedEffect(pendingSubmissionsSummary) {
        if (pendingSubmissionsSummary?.hasPendingSubmissions() == false) {
            isExiting = true
            delay(3.seconds)
            onExit()
        } else {
            isExiting = false
        }
    }

    BaseDialog(
        title = stringResource(R.string.retroachievements_unsynchronized_data),
        onDismiss = { },
        content = {
            Box(modifier = Modifier.padding(it)) {
                if (isExiting) {
                    ExitingInformation()
                } else {
                    Content(
                        initialPendingSubmissionsSummary = initialPendingSubmissionsSummary,
                        pendingSubmissionsSummary = pendingSubmissionsSummary,
                    )
                }
            }
        },
        buttons = {
            DialogButton(
                text = stringResource(R.string.cancel),
                onClick = onCancel,
            )
            DialogButton(
                text = stringResource(R.string.exit),
                onClick = onExit,
            )
        },
    )
}

@Composable
private fun Content(
    initialPendingSubmissionsSummary: RetroAchievementsSubmissionHandler.PendingSubmissionsSummary?,
    pendingSubmissionsSummary: RetroAchievementsSubmissionHandler.PendingSubmissionsSummary?,
) {
    Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
        TerminalText(stringResource(R.string.retroachievements_unsynchronized_data_info))
        Column {
            if ((initialPendingSubmissionsSummary?.pendingAchievements ?: 0) > 0) {
                PendingLine(R.plurals.retroachievements_pending_achievement_unlocks, pendingSubmissionsSummary?.pendingAchievements ?: 0)
            }
            if ((initialPendingSubmissionsSummary?.pendingLeaderboardSubmissions ?: 0) > 0) {
                PendingLine(R.plurals.retroachievements_pending_leaderboard_entries, pendingSubmissionsSummary?.pendingLeaderboardSubmissions ?: 0)
            }
        }
        // Before the rest, so it's seen in a low window
        TerminalText(stringResource(R.string.retroachievements_unsynchronized_data_loss_info), color = TerminalTheme.colors.danger)
        TerminalText(stringResource(R.string.retroachievements_unsynchronized_data_connect_internet))
    }
}

/** What still waits to be sent, with its state at the end. */
@Composable
private fun PendingLine(@PluralsRes text: Int, count: Int) {
    val colors = TerminalTheme.colors
    val isSent = count == 0
    Row(
        Modifier.fillMaxWidth().terminalDashedDivider(colors.line).padding(vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TerminalText(pluralStringResource(text, count, count), Modifier.weight(1f), color = colors.ink)
        val state = stringResource(if (isSent) R.string.terminal_sync_sent else R.string.terminal_sync_waiting)
        TerminalText(state.terminalCaps(), style = TerminalTheme.typography.mono12.spaced(), color = if (isSent) colors.ink else colors.dim, maxLines = 1)
    }
}

@Composable
private fun ExitingInformation() {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        TerminalText(stringResource(R.string.retroachievements_unsynchronized_data_synchronized), color = TerminalTheme.colors.ink)
        TerminalText(stringResource(R.string.retroachievements_unsynchronized_data_exiting))
    }
}

@Preview(showBackground = true)
@Composable
private fun PendingSubmissionsDialogPreview() {
    MelonTheme {
        Content(
            initialPendingSubmissionsSummary = RetroAchievementsSubmissionHandler.PendingSubmissionsSummary(
                pendingAchievements = 3,
                pendingLeaderboardSubmissions = 1,
            ),
            pendingSubmissionsSummary = RetroAchievementsSubmissionHandler.PendingSubmissionsSummary(
                pendingAchievements = 3,
                pendingLeaderboardSubmissions = 0,
            )
        )
    }
}

@Preview(showBackground = true)
@Composable
private fun PendingSubmissionsDialogExitingPreview() {
    MelonTheme {
        ExitingInformation()
    }
}
