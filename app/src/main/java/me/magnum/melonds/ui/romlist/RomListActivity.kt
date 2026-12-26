package me.magnum.melonds.ui.romlist

import android.app.ActivityManager
import android.app.ActivityOptions
import android.content.ComponentName
import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.KeyEvent
import android.widget.Toast
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.core.content.getSystemService
import androidx.core.graphics.drawable.toDrawable
import androidx.core.splashscreen.SplashScreen.Companion.installSplashScreen
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.window.layout.WindowMetricsCalculator
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.flow.collectLatest
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.DownloadProgress
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.appupdate.AppUpdate
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.setStatusBarHidden
import me.magnum.melonds.impl.backup.PendingSettingsRestore
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.ui.common.DualScreenLayoutController
import me.magnum.melonds.parcelables.RomParcelable
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.rom.EmulatorLaunchValidatorDelegate
import me.magnum.melonds.ui.common.rom.RomLauncher
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalColors
import me.magnum.melonds.ui.dsiwaremanager.DSiWareManagerActivity
import me.magnum.melonds.ui.emulator.EmulatorActivity
import me.magnum.melonds.ui.romdetails.RomDetailsActivity
import me.magnum.melonds.ui.romlist.ui.CoverDownloadDialog
import me.magnum.melonds.ui.romlist.ui.DialogAction
import me.magnum.melonds.ui.romlist.ui.DownloadProgressDialog
import me.magnum.melonds.ui.romlist.ui.NightlyUpdateDialog
import me.magnum.melonds.ui.romlist.ui.ProdUpdateAvailableDialog
import me.magnum.melonds.ui.romlist.ui.RomListScreen
import me.magnum.melonds.ui.romlist.ui.RomMatchDialog
import me.magnum.melonds.ui.romlist.ui.TerminalDialog
import me.magnum.melonds.ui.romlist.ui.isLowWindow
import me.magnum.melonds.ui.romlist.ui.rememberLibraryScreenState
import me.magnum.melonds.ui.settings.SettingsActivity
import javax.inject.Inject

@AndroidEntryPoint
class RomListActivity : AppCompatActivity() {

    private val viewModel: RomListViewModel by viewModels()
    private val updatesViewModel: UpdatesViewModel by viewModels()
    private val matchViewModel: RomMatchViewModel by viewModels()

    @Inject
    lateinit var romLauncher: RomLauncher

    @Inject
    lateinit var dualScreenLayoutController: DualScreenLayoutController

    @Inject
    lateinit var secondaryDisplaySelector: SecondaryDisplaySelector

    @Inject
    lateinit var settingsRepository: SettingsRepository

    @Inject
    lateinit var coverDownloadQuestion: CoverDownloadQuestion

    private val libraryKeys = LibraryKeys()

    private var ownDisplayInsets: OwnDisplayInsets? = null

    // As the library last told, or before its first layout as the window's bounds say
    private var isWindowLow = false

    // Null until the first call, which always counts, as a resize can hand the old activity's window with its hidden bar to this one
    private var hidesStatusBar: Boolean? = null

    /** The URI of the game that just ended, until the library has asked for the focus on it. */
    private var endedGame by mutableStateOf<String?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        installSplashScreen()
        super.onCreate(savedInstanceState)

        // Return before the view models and library UI exist, so a frontend launch starts no scan; finishing makes Back go to the frontend
        if (savedInstanceState == null && forwardRomViewIntent(intent)) {
            finish()
            return
        }

        // After a VIEW launch, or with a GBA game that runs without the library under it, the launcher icon adds this activity over the game
        if (savedInstanceState == null && !isTaskRoot && intent.action == Intent.ACTION_MAIN && intent.hasCategory(Intent.CATEGORY_LAUNCHER)) {
            openLibraryBesideGbaGame()
            // Finishing restores the game's task
            finish()
            return
        }

        val emulatorLauncherValidatorDelegate = EmulatorLaunchValidatorDelegate(this, object : EmulatorLaunchValidatorDelegate.Callback {
            override fun onRomValidated(rom: Rom) {
                romLauncher.startRom(this@RomListActivity, rom)
            }

            override fun onFirmwareValidated(consoleType: ConsoleType) {
                val intent = EmulatorActivity.getFirmwareEmulatorActivityIntent(this@RomListActivity, consoleType)
                romLauncher.startEmulator(this@RomListActivity, intent, gbaDisplayId = null)
            }

            override fun onValidationAborted() {
                // Do nothing
            }
        })

        endedGame = savedInstanceState?.getString(KEY_ENDED_GAME)
        readEndedGame(intent, isRestored = savedInstanceState != null)

        applyWindowColors()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) ownDisplayInsets = OwnDisplayInsets(this, findViewById(android.R.id.content))
        // Before the first frame, so the bar is not seen leaving
        val windowSize = WindowMetricsCalculator.getOrCreate().computeCurrentWindowMetrics(this)
        onLowWindowChange(isLowWindow(windowSize.widthDp.dp, windowSize.heightDp.dp))

        // Whether a settings restore was applied when the app started, read only on this screen's first creation since it can be read once
        val restoreResult = if (savedInstanceState == null) PendingSettingsRestore.consumeResult(this) else null

        setContent {
            val roms by viewModel.roms.collectAsStateWithLifecycle()
            val romScanningStatus by viewModel.romScanningStatus.collectAsStateWithLifecycle(initialValue = RomScanningStatus.NOT_SCANNING)
            val hasSearchDirectories by viewModel.hasSearchDirectories.collectAsStateWithLifecycle(initialValue = true)
            val viewMode by viewModel.viewMode.collectAsStateWithLifecycle()
            val sortingMode by viewModel.sortingMode.collectAsStateWithLifecycle()
            val sortingOrder by viewModel.sortingOrder.collectAsStateWithLifecycle()

            var currentUpdate by remember { mutableStateOf<AppUpdate?>(null) }
            var downloadProgress by remember { mutableStateOf<DownloadProgress?>(null) }
            var showInvalidDirectoryDialog by remember { mutableStateOf(false) }
            // Saveable, so the message survives a rotation, since the result can only be read once
            var restoreResultToShow by rememberSaveable { mutableStateOf(restoreResult) }

            LaunchedEffect(Unit) {
                updatesViewModel.appUpdate.collectLatest {
                    currentUpdate = it
                }
            }

            LaunchedEffect(Unit) {
                updatesViewModel.updateDownloadProgressEvent.collectLatest { progress ->
                    when (progress) {
                        is DownloadProgress.DownloadUpdate -> {
                            downloadProgress = progress
                        }
                        is DownloadProgress.DownloadComplete -> {
                            downloadProgress = null
                        }
                        is DownloadProgress.DownloadFailed -> {
                            downloadProgress = null
                            Toast.makeText(this@RomListActivity, R.string.update_download_failed, Toast.LENGTH_LONG).show()
                        }
                    }
                }
            }

            LaunchedEffect(Unit) {
                viewModel.invalidDirectoryAccessEvent.collectLatest {
                    showInvalidDirectoryDialog = true
                }
            }

            // The current style comes first, so the first frame has the player's colors
            val terminalStyle by remember { settingsRepository.observeTerminalStyle() }.collectAsStateWithLifecycle(remember { settingsRepository.getTerminalStyle() })
            val coverDownloadAnswer by remember { settingsRepository.observeCoverDownloadAnswer() }.collectAsState(remember { settingsRepository.getCoverDownloadAnswer() })
            val art = remember { GameArtSource(viewModel::getCachedRomIcon, viewModel::getRomIcon, viewModel::getCachedGameTint, viewModel::getGameTint) }

            // A change between the two light themes makes no new activity
            LaunchedEffect(terminalStyle.manila) { applyWindowColors() }

            val libraryState = rememberLibraryScreenState()
            TerminalTheme(isSystemInDarkTheme(), terminalStyle) {
                RomListScreen(
                    roms = roms,
                    isRefreshing = romScanningStatus == RomScanningStatus.SCANNING,
                    hasSearchDirectories = hasSearchDirectories,
                    onSearchQueryChange = viewModel::setRomSearchQuery,
                    sortingMode = sortingMode,
                    sortingOrder = sortingOrder,
                    onSortChange = viewModel::setRomSorting,
                    viewMode = viewMode,
                    onViewModeChange = viewModel::setRomListViewMode,
                    onFirmwareBoot = { consoleType ->
                        emulatorLauncherValidatorDelegate.validateFirmware(consoleType)
                    },
                    onRomSelected = { rom ->
                        emulatorLauncherValidatorDelegate.validateRom(rom)
                    },
                    onRomConfigClick = { rom ->
                        val intent = Intent(this@RomListActivity, RomDetailsActivity::class.java).apply {
                            putExtra(RomDetailsActivity.KEY_ROM, RomParcelable(rom))
                            // A quick second tap must not open them twice
                            addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP)
                        }
                        startActivity(intent)
                    },
                    onRefresh = viewModel::refreshRoms,
                    onDirectorySelected = viewModel::addRomSearchDirectory,
                    onNavigateToSettings = {
                        val intent = Intent(this@RomListActivity, SettingsActivity::class.java)
                        startActivity(intent)
                    },
                    onNavigateToDsiWareManager = {
                        val intent = Intent(this@RomListActivity, DSiWareManagerActivity::class.java)
                        startActivity(intent)
                    },
                    art = art,
                    loadSavedSlots = viewModel::getSavedSlots,
                    romMetadata = viewModel.romMetadata,
                    downloadsCovers = coverDownloadAnswer == true,
                    hasRetroAchievementsWebApiKey = viewModel::hasRetroAchievementsWebApiKey,
                    onFixMatch = { rom, isChange ->
                        val initialQuery = rom.config.customName ?: rom.name.ifBlank { rom.fileName.substringBeforeLast('.') }
                        matchViewModel.open(rom.retroAchievementsHash, rom.system, initialQuery, isChange)
                    },
                    onRemoveMatch = { rom -> matchViewModel.removeMatch(rom.retroAchievementsHash) },
                    keys = libraryKeys,
                    onLowWindowChange = ::onLowWindowChange,
                    endedGame = endedGame,
                    onEndedGameTaken = { endedGame = null },
                    state = libraryState,
                )

                val matchTarget by matchViewModel.target.collectAsStateWithLifecycle()
                matchTarget?.let { target ->
                    val query by matchViewModel.query.collectAsStateWithLifecycle()
                    val gameList by matchViewModel.gameList.collectAsStateWithLifecycle()
                    val search by matchViewModel.search.collectAsStateWithLifecycle()
                    RomMatchDialog(
                        isChange = target.isChange,
                        query = query,
                        gameList = gameList,
                        results = currentResults(gameList, target.system, query, search),
                        onQueryChange = matchViewModel::setQuery,
                        onPick = matchViewModel::pick,
                        onDismissRequest = matchViewModel::close,
                    )
                }

                currentUpdate?.let { update ->
                    when (update.type) {
                        AppUpdate.Type.PRODUCTION -> {
                            ProdUpdateAvailableDialog(
                                update = update,
                                onUpdate = {
                                    currentUpdate = null
                                    downloadProgress = DownloadProgress.DownloadUpdate(0, 0)
                                    updatesViewModel.downloadUpdate(update)
                                },
                                onSkip = {
                                    updatesViewModel.skipUpdate(update)
                                    currentUpdate = null
                                },
                                onDismiss = {
                                    currentUpdate = null
                                },
                            )
                        }
                        AppUpdate.Type.NIGHTLY -> {
                            NightlyUpdateDialog(
                                onUpdate = {
                                    currentUpdate = null
                                    downloadProgress = DownloadProgress.DownloadUpdate(0, 0)
                                    updatesViewModel.downloadUpdate(update)
                                },
                                onDismiss = {
                                    updatesViewModel.skipUpdate(update)
                                    currentUpdate = null
                                },
                            )
                        }
                    }
                }

                (downloadProgress as? DownloadProgress.DownloadUpdate)?.let { progress ->
                    DownloadProgressDialog(
                        downloadProgress = progress,
                        onMoveToBackground = {
                            downloadProgress = null
                        },
                    )
                }

                val ok = stringResource(R.string.ok)
                if (showInvalidDirectoryDialog) {
                    val close = { showInvalidDirectoryDialog = false }
                    TerminalDialog(stringResource(R.string.error_invalid_directory), listOf(DialogAction(ok, close)), close) {
                        TerminalText(stringResource(R.string.error_invalid_directory_description))
                    }
                }

                restoreResultToShow?.let { restoreSucceeded ->
                    val close = { restoreResultToShow = null }
                    TerminalDialog(title = null, listOf(DialogAction(ok, close)), close) {
                        TerminalText(stringResource(if (restoreSucceeded) R.string.settings_restore_success else R.string.settings_restore_failed_kept))
                    }
                }

                val shouldAskAboutCovers by coverDownloadQuestion.shouldAsk.collectAsStateWithLifecycle(initialValue = false)
                val isOtherDialogOpen = matchTarget != null || currentUpdate != null || downloadProgress != null || showInvalidDirectoryDialog || restoreResultToShow != null
                val canAskAboutCovers = shouldAskAboutCovers && !isOtherDialogOpen && !libraryState.isCovered && !libraryState.isSearchActive
                // It opens only while this window has the focus, which the alerts of a failed launch take; once open, it has the focus itself
                val isWindowFocused = LocalWindowInfo.current.isWindowFocused
                var isAskingAboutCovers by remember { mutableStateOf(false) }
                LaunchedEffect(canAskAboutCovers, isWindowFocused) {
                    isAskingAboutCovers = canAskAboutCovers && (isAskingAboutCovers || isWindowFocused)
                }
                if (canAskAboutCovers && isAskingAboutCovers) {
                    CoverDownloadDialog(onAnswer = coverDownloadQuestion::answer, onDismiss = coverDownloadQuestion::close)
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        // The setting may have changed
        updateStatusBar()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) ownDisplayInsets?.checkDisplay()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) ownDisplayInsets?.checkDisplay()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        return libraryKeys.handle(event.keyCode, event.action == KeyEvent.ACTION_DOWN, event.repeatCount) || super.dispatchKeyEvent(event)
    }

    private fun onLowWindowChange(isLow: Boolean) {
        isWindowLow = isLow
        updateStatusBar()
    }

    /** Leaves the height of a low window to the games, unless the player's setting keeps the status bar. */
    private fun updateStatusBar() {
        val hides = isWindowLow && !settingsRepository.showStatusBar()
        if (hides == hidesStatusBar) return
        hidesStatusBar = hides
        window.setStatusBarHidden(hides)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) ownDisplayInsets?.hidesStatusBar = hides
    }

    /** Gives the system's bars icons that can be seen on the theme's ground; a change between dark and light makes a new activity. */
    private fun applyWindowColors() {
        val barStyle = SystemBarStyle.auto(Color.TRANSPARENT, Color.TRANSPARENT)
        enableEdgeToEdge(barStyle, barStyle)
        val isDark = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
        // Behind the first frame and whatever a resize uncovers; the ground is the same with every accent
        val manila = settingsRepository.getTerminalStyle().manila
        window.setBackgroundDrawable(terminalColors(isDark, TerminalAccent.MELON, manila).ground.toArgb().toDrawable())
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        if (!forwardRomViewIntent(intent)) {
            readEndedGame(intent, isRestored = false)
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(KEY_ENDED_GAME, endedGame)
    }

    /** Takes the game that ended from [intent]; any app can send one, so it's only ever compared with the games in the list. */
    private fun readEndedGame(intent: Intent, isRestored: Boolean) {
        if (!mayNameEndedGame(isRestored, intent.flags)) {
            return
        }
        // Before Android 13, reading any extra throws if another one is of a class this app doesn't have
        runCatching { intent.getStringExtra(KEY_ENDED_GAME) }
            .onFailure { Log.w(TAG, "Could not read the extras of a start", it) }
            .getOrNull()?.let { endedGame = it }
    }

    /** Starts the ROM in a frontend's VIEW intent in the emulator; false when it is not such a request or the URI cannot be passed on. */
    private fun forwardRomViewIntent(intent: Intent): Boolean {
        val romUri = intent.data
        if (intent.action != Intent.ACTION_VIEW || romUri == null) {
            return false
        }

        // The frontend granted read access to this activity only, so pass the grant on to the emulator
        val emulatorIntent = Intent(this, EmulatorActivity::class.java).apply {
            data = romUri
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        return try {
            // A frontend's start, so the game gets a task of its own on a device with a second screen
            romLauncher.startEmulator(this, emulatorIntent, gbaDisplayId = null, isFromOurUi = false)
            true
        } catch (e: SecurityException) {
            // The sender gave no read grant for the URI, so it can't be passed on
            Log.w(TAG, "Could not forward the ROM URI to the emulator", e)
            false
        }
    }

    /** A GBA game keeps the other screen free, so the library the player asked for opens there in its own task. */
    private fun openLibraryBesideGbaGame() {
        val gameDisplayId = dualScreenLayoutController.getGbaGameDisplayIdInTask(taskId) ?: return
        val displayId = GbaScreenPlacement.otherDisplayId(gameDisplayId, secondaryDisplaySelector.getSecondScreen(this)?.displayId) ?: return
        // A library already beside the game comes forward instead of a second one
        val libraryTaskId = dualScreenLayoutController.getLibraryTaskIdOnDisplay(displayId)
        if (libraryTaskId != null) {
            runCatching { getSystemService<ActivityManager>()?.moveTaskToFront(libraryTaskId, 0) }.onFailure { Log.w(TAG, "Could not bring the library forward", it) }
            return
        }
        // The launcher's intent, so a later tap on the icon brings this task back
        val libraryIntent = Intent.makeMainActivity(ComponentName(this, RomListActivity::class.java))
            .addCategory(Intent.CATEGORY_LAUNCHER)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_MULTIPLE_TASK)
        try {
            startActivity(libraryIntent, ActivityOptions.makeBasic().setLaunchDisplayId(displayId).toBundle())
        } catch (e: SecurityException) {
            Log.w(TAG, "Could not open the library beside the GBA game", e)
        } catch (e: IllegalArgumentException) {
            // The display went away in the meantime
            Log.w(TAG, "Could not open the library beside the GBA game", e)
        }
    }

    companion object {
        /** The URI of the game that just ended, for the library that opens after it to put the focus on. */
        const val KEY_ENDED_GAME = "ended_game"

        private const val TAG = "RomListActivity"
    }
}