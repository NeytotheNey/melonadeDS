package me.magnum.melonds.ui.cheats.ui

import android.content.res.Resources
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.compose.animation.EnterTransition
import androidx.compose.animation.ExitTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.foundation.background
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.unit.IntOffset
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.toRoute
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.FilePickerContract
import me.magnum.melonds.ui.cheats.CheatsNavigation
import me.magnum.melonds.ui.cheats.CheatsViewModel
import me.magnum.melonds.ui.cheats.model.CheatFileImportResult
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.rememberTerminalMotion

private val SlideSpec = tween<IntOffset>(TerminalMotion.WIPE_MS)

@Composable
fun CheatsScreen(
    viewModel: CheatsViewModel,
    initialScreen: CheatsNavigation,
) {
    val navController = rememberNavController()
    val resources = LocalResources.current
    val snackbarHostState = remember { SnackbarHostState() }
    val coroutineScope = rememberCoroutineScope()
    val navigateBack: () -> Unit = {
        if (navController.previousBackStackEntry == null) {
            // The loading screen is not a back stack entry, so the first screen has no previousBackStackEntry
            viewModel.commitCheatChanges()
        } else {
            navController.navigateUp()
        }
    }

    LaunchedEffect(Unit) {
        viewModel.openGamesEvent.collect {
            navController.navigate(CheatsNavigation.GameList)
        }
    }
    LaunchedEffect(Unit) {
        viewModel.openFoldersEvent.collect {
            navController.navigate(CheatsNavigation.GameFolders(it.newTitle))
        }
    }
    LaunchedEffect(Unit) {
        viewModel.openCheatsEvent.collect {
            navController.navigate(CheatsNavigation.FolderCheats(it.newTitle))
        }
    }
    val cheatFilePicker = rememberLauncherForActivityResult(FilePickerContract(Permission.READ)) { uri ->
        if (uri != null) {
            viewModel.importGbaCheatFile(uri)
        }
    }
    LaunchedEffect(Unit) {
        viewModel.cheatFileImportEvent.collect {
            snackbarHostState.showSnackbar(cheatFileImportMessage(resources, it))
        }
    }
    LaunchedEffect(Unit) {
        viewModel.openEnabledCheatsEvent.collect {
            navController.navigate(CheatsNavigation.EnabledCheats)
        }
    }

    BackHandler {
        navigateBack()
    }

    val slides = rememberTerminalMotion().wipes
    NavHost(
        navController = navController,
        startDestination = initialScreen,
        modifier = Modifier.background(TerminalTheme.colors.ground),
        enterTransition = { if (slides) slideInHorizontally(SlideSpec) { it } else EnterTransition.None },
        exitTransition = { if (slides) slideOutHorizontally(SlideSpec) { -it } else ExitTransition.None },
        popEnterTransition = { if (slides) slideInHorizontally(SlideSpec) { -it } else EnterTransition.None },
        popExitTransition = { if (slides) slideOutHorizontally(SlideSpec) { it } else ExitTransition.None },
        predictivePopEnterTransition = { if (slides) slideInHorizontally(SlideSpec) { -it } else EnterTransition.None },
        predictivePopExitTransition = { if (slides) slideOutHorizontally(SlideSpec) { it } else ExitTransition.None },
    ) {
        composable<CheatsNavigation.GameList> {
            val games by viewModel.games.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

            GameListScreen(
                games = games,
                snackbarHostState = snackbarHostState,
                onGameClick = { viewModel.setSelectedGame(it) },
                onBackClick = navigateBack,
            )
        }
        composable<CheatsNavigation.GameFolders> { entry ->
            val folders by viewModel.folders.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

            FolderListScreen(
                gameName = entry.toRoute<CheatsNavigation.GameFolders>().gameName,
                folders = folders,
                snackbarHostState = snackbarHostState,
                onFolderClick = { viewModel.setSelectedFolder(it) },
                onAddFolder = { viewModel.addFolder(it) },
                // Only a GBA game reads cheat files; the import makes a folder, so it sits on the folder list
                onImportCheatFile = if (viewModel.isGbaGame) ({ cheatFilePicker.launch(null to null) }) else null,
                onEnabledCheatsClick = { viewModel.openEnabledCheats() },
                onBackClick = navigateBack,
                onDeleteFolderClick = {
                    val deletedFolder = viewModel.deleteFolder(it) ?: return@FolderListScreen
                    // Started at once, so the finally block runs even when the screen goes before the next frame
                    coroutineScope.launch(start = CoroutineStart.UNDISPATCHED) {
                        try {
                            val result = snackbarHostState.showSnackbar(
                                message = resources.getString(R.string.cheat_folder_deleted, it.name),
                                actionLabel = resources.getString(R.string.undo),
                                duration = SnackbarDuration.Short,
                            )
                            if (result == SnackbarResult.ActionPerformed) {
                                viewModel.undoFolderDeletion(deletedFolder)
                            }
                        } finally {
                            // The Undo ends with its snackbar (tapped, timed out or gone with the screen), which shows only after earlier ones end
                            viewModel.forgetFolderDeletion(deletedFolder)
                        }
                    }
                },
            )
        }
        composable<CheatsNavigation.FolderCheats> { entry ->
            val cheats by viewModel.folderCheats.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

            CheatListScreen(
                folderName = entry.toRoute<CheatsNavigation.FolderCheats>().folderName,
                cheats = cheats,
                isGbaGame = viewModel.isGbaGame,
                snackbarHostState = snackbarHostState,
                onEnabledCheatsClick = { viewModel.openEnabledCheats() },
                onBackClick = navigateBack,
                onCheatClick = { viewModel.toggleCheat(it) },
                onAddNewCheat = viewModel::addNewCheat,
                onUpdateCheat = viewModel::updateCheat,
                onDeleteCheatClick = {
                    val deletedCheat = viewModel.deleteCheat(it) ?: return@CheatListScreen
                    // The snackbar holds the cheat's undo entry, which needs no cleanup
                    coroutineScope.launch {
                        val result = snackbarHostState.showSnackbar(
                            message = resources.getString(R.string.cheat_deleted, it.name),
                            actionLabel = resources.getString(R.string.undo),
                            duration = SnackbarDuration.Short,
                        )
                        if (result == SnackbarResult.ActionPerformed) {
                            viewModel.undoCheatDeletion(deletedCheat)
                        }
                    }
                },
            )
        }
        composable<CheatsNavigation.EnabledCheats> {
            val cheats by viewModel.selectedGameCheats.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

            EnabledCheatsListScreen(
                cheats = cheats,
                snackbarHostState = snackbarHostState,
                onCheatClick = { viewModel.toggleCheat(it.cheat) },
                onBackClick = navigateBack,
            )
        }
    }
}

private fun cheatFileImportMessage(resources: Resources, result: CheatFileImportResult): String {
    return when (result) {
        is CheatFileImportResult.Imported -> resources.getQuantityString(R.plurals.gba_cheat_import_done, result.count, result.count, result.skipped)
        is CheatFileImportResult.FolderExists -> resources.getString(R.string.gba_cheat_import_folder_exists, result.folderName)
        CheatFileImportResult.Empty -> resources.getString(R.string.gba_cheat_import_empty)
        CheatFileImportResult.Unsupported -> resources.getString(R.string.gba_cheat_import_unsupported)
        CheatFileImportResult.TooLarge -> resources.getString(R.string.gba_cheat_import_too_large)
        CheatFileImportResult.ReadFailed -> resources.getString(R.string.gba_cheat_import_failed)
    }
}
