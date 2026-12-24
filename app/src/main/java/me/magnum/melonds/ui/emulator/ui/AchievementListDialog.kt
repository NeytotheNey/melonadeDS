package me.magnum.melonds.ui.emulator.ui

import android.content.Intent
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.core.net.toUri
import kotlinx.coroutines.flow.collectLatest
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.emulator.EmulatorRetroAchievementsViewModel
import me.magnum.melonds.ui.emulator.pause.rememberFrozenBackdrop
import me.magnum.melonds.ui.romlist.ui.backdrop
import me.magnum.melonds.ui.theme.MelonTheme

/** The game's achievements over a blurred picture of its paused [gameScreens], or over the plain ground without one. */
@Composable
fun AchievementListDialog(
    viewModel: EmulatorRetroAchievementsViewModel,
    gameScreens: List<ImageBitmap?>,
    onDismiss: () -> Unit,
) {
    Dialog(
        properties = DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false),
        onDismissRequest = onDismiss,
    ) {
        val context = LocalContext.current
        val achievementListState by viewModel.uiState.collectAsState()

        LaunchedEffect(Unit) {
            // Load now so old data is dropped and a newly loaded ROM shows its own achievements
            viewModel.retryLoadAchievements()
            viewModel.viewAchievementEvent.collectLatest {
                val intent = Intent(Intent.ACTION_VIEW, it.toUri())
                context.startActivity(intent)
            }
        }

        // Dark in either theme, as it lies over the game
        MelonTheme(isDarkTheme = true) {
            val ground = TerminalTheme.colors.ground
            val picture = rememberFrozenBackdrop(gameScreens)
            Box(Modifier.fillMaxSize().background(ground).then(if (picture != null) Modifier.backdrop(picture, ground, window = null) else Modifier)) {
                AchievementList(
                    modifier = Modifier.fillMaxSize().safeDrawingPadding(),
                    state = achievementListState,
                    onViewAchievement = viewModel::viewAchievement,
                    onRetry = viewModel::retryLoadAchievements,
                    onDismiss = onDismiss,
                )
            }
        }
    }
}