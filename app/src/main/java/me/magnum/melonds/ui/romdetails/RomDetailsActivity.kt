package me.magnum.melonds.ui.romdetails

import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.view.KeyEvent
import android.widget.Toast
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.core.net.toUri
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.parcelables.RomParcelable
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.rom.EmulatorLaunchValidatorDelegate
import me.magnum.melonds.ui.common.rom.RomLauncher
import me.magnum.melonds.ui.romdetails.model.LuaScriptEvent
import me.magnum.melonds.ui.romdetails.model.SaveBackupEvent
import me.magnum.melonds.ui.romdetails.ui.RomDetailsScreen
import me.magnum.melonds.ui.theme.MelonTheme
import javax.inject.Inject

@AndroidEntryPoint
class RomDetailsActivity : AppCompatActivity() {

    companion object {
        const val KEY_ROM = "rom"
        private const val KEY_OPENED_FROM_GAME = "opened_from_game"

        /** Opens the settings of [rom] over its running game, so leaving them or Play goes back to the game. */
        fun getIntentFromGame(context: Context, rom: Rom): Intent {
            return Intent(context, RomDetailsActivity::class.java)
                .putExtra(KEY_ROM, RomParcelable(rom))
                .putExtra(KEY_OPENED_FROM_GAME, true)
        }
    }

    private val romDetailsViewModel by viewModels<RomDetailsViewModel>()
    private val romRetroAchievementsViewModel by viewModels<RomDetailsRetroAchievementsViewModel>()

    @Inject
    lateinit var romLauncher: RomLauncher

    @Inject
    lateinit var settingsRepository: SettingsRepository

    private val keys = RomDetailsKeys()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        val emulatorLauncherValidatorDelegate = EmulatorLaunchValidatorDelegate(this, object : EmulatorLaunchValidatorDelegate.Callback {
            override fun onRomValidated(rom: Rom) {
                romLauncher.startRom(this@RomDetailsActivity, rom)
            }

            override fun onFirmwareValidated(consoleType: ConsoleType) {
                // Do nothing (can't launch firmware fro this screen)
            }

            override fun onValidationAborted() {
                // Do nothing
            }
        })

        val isOpenedFromGame = intent.getBooleanExtra(KEY_OPENED_FROM_GAME, false)
        setContent {
            val rom by romDetailsViewModel.rom.collectAsState()
            val romMetadata by romDetailsViewModel.romMetadata.collectAsStateWithLifecycle()
            val coverDownloadAnswer by remember { settingsRepository.observeCoverDownloadAnswer() }.collectAsState(remember { settingsRepository.getCoverDownloadAnswer() })
            val romConfig by romDetailsViewModel.romConfigUiState.collectAsState()
            val saveBackups by romDetailsViewModel.saveBackups.collectAsState()

            val retroAchievementsUiState by romRetroAchievementsViewModel.uiState.collectAsState()

            LaunchedEffect(null) {
                romRetroAchievementsViewModel.viewAchievementEvent.collect {
                    launchViewAchievementIntent(it)
                }
            }

            LaunchedEffect(null) {
                romDetailsViewModel.luaScriptEvent.collect {
                    val message = when (it) {
                        LuaScriptEvent.FolderPickFailed -> R.string.lua_script_folder_pick_failed
                    }
                    Toast.makeText(this@RomDetailsActivity, message, Toast.LENGTH_LONG).show()
                }
            }

            LaunchedEffect(null) {
                romDetailsViewModel.saveBackupEvent.collect {
                    val message = when (it) {
                        SaveBackupEvent.RESTORED -> R.string.save_backup_restored
                        SaveBackupEvent.GAME_RUNNING -> R.string.save_backup_restore_game_running
                        SaveBackupEvent.BACKUP_FAILED -> R.string.save_backup_restore_backup_failed
                        SaveBackupEvent.FAILED -> R.string.save_backup_restore_failed
                    }
                    Toast.makeText(this@RomDetailsActivity, message, Toast.LENGTH_LONG).show()
                }
            }

            val art = remember {
                with(romDetailsViewModel) { GameArtSource(::getCachedRomIcon, ::getRomIcon, ::getCachedGameTint, ::getGameTint) }
            }

            MelonTheme {
                RomDetailsScreen(
                    rom = rom,
                    art = art,
                    romMetadata = romMetadata,
                    downloadsCovers = coverDownloadAnswer == true,
                    romConfigUiState = romConfig,
                    saveBackupsUiState = saveBackups,
                    retroAchievementsUiState = retroAchievementsUiState,
                    isOpenedFromGame = isOpenedFromGame,
                    keys = keys,
                    onNavigateBack = {
                        // Up goes to the ROM list, which would leave the game's task
                        if (isOpenedFromGame) finish() else onNavigateUp()
                    },
                    onLaunchRom = {
                        if (isOpenedFromGame) finish() else emulatorLauncherValidatorDelegate.validateRom(it)
                    },
                    onRomConfigUpdate = {
                        romDetailsViewModel.onRomConfigUpdateEvent(it)
                    },
                    onModsTabShown = {
                        romDetailsViewModel.syncLuaScripts()
                    },
                    onRetroAchievementsLogin = { username, password ->
                        romRetroAchievementsViewModel.login(username, password)
                    },
                    onRetroAchievementsRetryLoad = {
                        romRetroAchievementsViewModel.retryLoadAchievements()
                    },
                    onViewAchievement = {
                        romRetroAchievementsViewModel.viewAchievement(it)
                    }
                )
            }
        }
    }

    override fun onResume() {
        super.onResume()
        // Refreshes state the emulator, settings or the script folder may have changed in the background
        romDetailsViewModel.refreshLuaScriptsHardcoreState()
        romDetailsViewModel.reloadRom()
        romDetailsViewModel.syncLuaScripts()
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        return keys.handle(event.keyCode, event.action == KeyEvent.ACTION_DOWN, event.repeatCount, event.isCanceled) || super.dispatchKeyEvent(event)
    }

    private fun launchViewAchievementIntent(achievementUrl: String) {
        val intent = Intent(Intent.ACTION_VIEW).apply {
            data = achievementUrl.toUri()
        }
        startActivity(intent)
    }
}
