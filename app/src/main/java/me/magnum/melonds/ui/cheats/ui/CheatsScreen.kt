package me.magnum.melonds.ui.cheats.ui

import android.content.res.Resources
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.exclude
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.outlined.CheckBox
import androidx.compose.material.icons.outlined.FileOpen
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.rememberVectorPainter
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import androidx.navigation.toRoute
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.launch
import kotlinx.serialization.ExperimentalSerializationApi
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.FilePickerContract
import me.magnum.melonds.ui.cheats.CheatsNavigation
import me.magnum.melonds.ui.cheats.CheatsViewModel
import me.magnum.melonds.ui.cheats.model.CheatFileImportResult
import me.magnum.melonds.ui.cheats.model.CheatsScreenUiState

@OptIn(ExperimentalSerializationApi::class, ExperimentalMaterial3Api::class)
@Composable
fun CheatsScreen(
    viewModel: CheatsViewModel,
    initialScreen: CheatsNavigation,
) {
    val enabledCheatsTitle = stringResource(R.string.enabled_cheats)
    val navController = rememberNavController()
    val currentBackStackEntry by navController.currentBackStackEntryAsState()
    val showEnabledCheatsButton by remember(currentBackStackEntry) {
        derivedStateOf {
            val currentRoute = currentBackStackEntry?.destination?.route?.substringBefore("/")
            currentRoute == CheatsNavigation.GameFolders.serializer().descriptor.serialName || currentRoute == CheatsNavigation.FolderCheats.serializer().descriptor.serialName
        }
    }
    // Only a GBA game reads cheat files; the import makes a folder, so it sits on the folder list
    val showImportCheatFileButton by remember(currentBackStackEntry) {
        derivedStateOf {
            viewModel.isGbaGame && currentBackStackEntry?.destination?.route?.substringBefore("/") == CheatsNavigation.GameFolders.serializer().descriptor.serialName
        }
    }
    val appBarTitle by remember(currentBackStackEntry) {
        derivedStateOf {
            val currentRoute = currentBackStackEntry?.destination?.route?.substringBefore("/")
            when (currentRoute) {
                CheatsNavigation.GameFolders.serializer().descriptor.serialName -> currentBackStackEntry?.toRoute<CheatsNavigation.GameFolders>()?.gameName
                CheatsNavigation.FolderCheats.serializer().descriptor.serialName -> currentBackStackEntry?.toRoute<CheatsNavigation.FolderCheats>()?.folderName
                CheatsNavigation.EnabledCheats.serializer().descriptor.serialName -> enabledCheatsTitle
                else -> null
            }
        }
    }
    val resources = LocalResources.current
    val snackbarHostState = remember { SnackbarHostState() }
    val coroutineScope = rememberCoroutineScope()
    val navigateBack = {
        if (navController.previousBackStackEntry == null) {
            // The first screen (the loading screen) is not considered as an entry. So, previousBackStackEntry will be null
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

    Scaffold(
        modifier = Modifier.fillMaxSize(),
        snackbarHost = { SnackbarHost(snackbarHostState) },
        topBar = {
            TopAppBar(
                title = {
                    Text(
                        text = appBarTitle ?: stringResource(R.string.cheats),
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                },
                navigationIcon = {
                    IconButton(onClick = { navigateBack() }) {
                        Icon(
                            painter = rememberVectorPainter(Icons.AutoMirrored.Filled.ArrowBack),
                            contentDescription = null,
                        )
                    }
                },
                actions = {
                    if (showImportCheatFileButton) {
                        IconButton(onClick = { cheatFilePicker.launch(null to null) }) {
                            Icon(
                                painter = rememberVectorPainter(Icons.Outlined.FileOpen),
                                contentDescription = stringResource(R.string.import_gba_cheat_file),
                            )
                        }
                    }
                    if (showEnabledCheatsButton) {
                        IconButton(onClick = { viewModel.openEnabledCheats() }) {
                            Icon(
                                painter = rememberVectorPainter(Icons.Outlined.CheckBox),
                                contentDescription = stringResource(R.string.enabled_cheats),
                            )
                        }
                    }
                },
                windowInsets = WindowInsets.safeDrawing.exclude(WindowInsets(bottom = Int.MAX_VALUE)),
            )
        },
        containerColor = MaterialTheme.colorScheme.surface,
        contentWindowInsets = WindowInsets.safeDrawing,
    ) { padding ->
        NavHost(
            navController = navController,
            startDestination = initialScreen,
            enterTransition = { slideInHorizontally { it } },
            exitTransition = { slideOutHorizontally { -it } },
            popEnterTransition = { slideInHorizontally { -it } },
            popExitTransition = { slideOutHorizontally { it } },
        ) {
            composable<CheatsNavigation.GameList> {
                val games by viewModel.games.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

                GameListScreen(
                    modifier = Modifier.fillMaxSize(),
                    contentPadding = padding,
                    games = games,
                    onGameClick = { viewModel.setSelectedGame(it) },
                )
            }
            composable<CheatsNavigation.GameFolders> {
                val folders by viewModel.folders.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

                FolderListScreen(
                    modifier = Modifier.fillMaxSize(),
                    contentPadding = padding,
                    folders = folders,
                    onFolderClick = { viewModel.setSelectedFolder(it) },
                    onAddFolder = { viewModel.addFolder(it) },
                    onDeleteFolderClick = {
                        if (!viewModel.deleteFolder(it)) {
                            return@FolderListScreen
                        }
                        // Started at once, so the finally block runs even when the screen goes before the next frame
                        coroutineScope.launch(start = CoroutineStart.UNDISPATCHED) {
                            try {
                                val result = snackbarHostState.showSnackbar(
                                    message = resources.getString(R.string.cheat_folder_deleted, it.name),
                                    actionLabel = resources.getString(R.string.undo),
                                    duration = SnackbarDuration.Short,
                                )
                                if (result == SnackbarResult.ActionPerformed) {
                                    viewModel.undoFolderDeletion(it)
                                }
                            } finally {
                                // The Undo ends with its snackbar: Undo tapped, timed out, or gone with the screen. Snackbars queue, so
                                // one shows only after the ones before it end
                                viewModel.forgetFolderDeletion(it)
                            }
                        }
                    },
                )
            }
            composable<CheatsNavigation.FolderCheats> {
                val cheats by viewModel.folderCheats.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

                CheatListScreen(
                    modifier = Modifier.fillMaxSize(),
                    contentPadding = padding,
                    cheats = cheats,
                    isGbaGame = viewModel.isGbaGame,
                    onCheatClick = { viewModel.toggleCheat(it) },
                    onAddNewCheat = viewModel::addNewCheat,
                    onUpdateCheat = viewModel::updateCheat,
                    onDeleteCheatClick = {
                        if (!viewModel.deleteCheat(it)) {
                            return@CheatListScreen
                        }
                        // Started at once, so the finally block runs even when the screen goes before the next frame
                        coroutineScope.launch(start = CoroutineStart.UNDISPATCHED) {
                            try {
                                val result = snackbarHostState.showSnackbar(
                                    message = resources.getString(R.string.cheat_deleted, it.name),
                                    actionLabel = resources.getString(R.string.undo),
                                    duration = SnackbarDuration.Short,
                                )
                                if (result == SnackbarResult.ActionPerformed) {
                                    viewModel.undoCheatDeletion(it)
                                }
                            } finally {
                                viewModel.forgetCheatDeletion(it)
                            }
                        }
                    },
                )
            }
            composable<CheatsNavigation.EnabledCheats> {
                val cheats by viewModel.selectedGameCheats.collectAsStateWithLifecycle(CheatsScreenUiState.Loading())

                EnabledCheatsListScreen(
                    modifier = Modifier.fillMaxSize(),
                    contentPadding = padding,
                    cheats = cheats,
                    onCheatClick = { viewModel.toggleCheat(it.cheat) }
                )
            }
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
