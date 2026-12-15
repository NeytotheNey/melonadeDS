package me.magnum.melonds.ui.romdetails.ui

import android.net.Uri
import android.view.KeyEvent
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.romdetails.model.RomConfigUiModel
import me.magnum.melonds.ui.romdetails.model.RomConfigUiState
import me.magnum.melonds.ui.romdetails.model.RomConfigUpdateEvent
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.romdetails.model.RomDetailsTab
import me.magnum.melonds.ui.romdetails.model.RomModsUiModel
import me.magnum.melonds.ui.romdetails.model.RomRetroAchievementsUiState
import me.magnum.melonds.ui.romdetails.model.SaveBackupsUiState
import me.magnum.melonds.ui.theme.MelonTheme
import me.magnum.rcheevosapi.model.RAAchievement
import java.util.Date

@Composable
fun RomDetailsScreen(
    rom: Rom,
    romMetadata: RomLibraryMetadata?,
    romConfigUiState: RomConfigUiState,
    saveBackupsUiState: SaveBackupsUiState,
    retroAchievementsUiState: RomRetroAchievementsUiState,
    onNavigateBack: () -> Unit,
    onLaunchRom: (Rom) -> Unit,
    onRomConfigUpdate: (RomConfigUpdateEvent) -> Unit,
    onModsTabShown: () -> Unit,
    onRetroAchievementsLogin: (username: String, password: String) -> Unit,
    onRetroAchievementsRetryLoad: () -> Unit,
    onViewAchievement: (RAAchievement) -> Unit,
) {
    // A GBA game has no achievements yet, so only its Config and Mods tabs show
    val tabCount = if (rom.system == RomSystem.GBA) 2 else RomDetailsTab.entries.size
    val pagerState = rememberPagerState(
        initialPage = RomDetailsTab.CONFIG.tabIndex,
        pageCount = { tabCount },
    )
    val focusRequester = remember { FocusRequester() }
    val pageFocusRequesters = remember { List(RomDetailsTab.entries.size) { FocusRequester() } }
    val coroutineScope = rememberCoroutineScope()
    val navigateToTab = remember(coroutineScope, pagerState) {
        { tab: RomDetailsTab ->
            coroutineScope.launch {
                pagerState.animateScrollToPage(tab.tabIndex)
                pageFocusRequesters[tab.tabIndex].requestFocus()
            }
            Unit
        }
    }

    // Settled, so swiping past the tab doesn't count
    LaunchedEffect(pagerState.settledPage) {
        if (pagerState.settledPage == RomDetailsTab.MODS.tabIndex) {
            onModsTabShown()
        }
    }

    // This screen opens by holding the confirm button on a library tile, and Play takes the focus
    val carriedOverKeyFilter = remember { CarriedOverKeyFilter() }

    Scaffold(
        modifier = Modifier.onPreviewKeyEvent {
            val nativeEvent = it.nativeKeyEvent
            if (carriedOverKeyFilter.shouldIgnore(nativeEvent.keyCode, nativeEvent.action == KeyEvent.ACTION_DOWN, nativeEvent.repeatCount)) {
                return@onPreviewKeyEvent true
            }

            if (it.nativeKeyEvent.action == KeyEvent.ACTION_DOWN) {
                when (it.key) {
                    Key.ButtonL1 -> {
                        if (pagerState.currentPage > 0) {
                            navigateToTab(RomDetailsTab.entries[pagerState.currentPage - 1])
                            return@onPreviewKeyEvent true
                        }
                    }
                    Key.ButtonR1 -> {
                        if (pagerState.currentPage < tabCount - 1) {
                            navigateToTab(RomDetailsTab.entries[pagerState.currentPage + 1])
                            return@onPreviewKeyEvent true
                        }
                    }
                    Key.ButtonStart -> onLaunchRom(rom)
                }
            }
            false
        },
        topBar = {
            RomHeaderUi(
                modifier = Modifier.fillMaxWidth(),
                rom = rom,
                metadata = romMetadata,
                pagerState = pagerState,
                initialFocusRequester = focusRequester,
                onLaunchRom = { onLaunchRom(rom) },
                onNavigateBack = onNavigateBack,
                onTabClicked = navigateToTab,
            )
        },
        containerColor = MaterialTheme.colorScheme.surface,
        contentWindowInsets = WindowInsets.safeDrawing,
    ) { padding ->
        HorizontalPager(
            modifier = Modifier.fillMaxSize(),
            state = pagerState,
        ) {
            val focusRequester = pageFocusRequesters[it]
            when (it) {
                RomDetailsTab.CONFIG.tabIndex -> {
                    RomConfigUi(
                        modifier = Modifier.fillMaxSize().focusRequester(focusRequester),
                        contentPadding = padding,
                        rom = rom,
                        romConfigUiState = romConfigUiState,
                        saveBackupsUiState = saveBackupsUiState,
                        onConfigUpdate = onRomConfigUpdate,
                    )
                }
                RomDetailsTab.MODS.tabIndex -> {
                    RomModsUi(
                        modifier = Modifier.fillMaxSize().focusRequester(focusRequester),
                        contentPadding = padding,
                        romConfigUiState = romConfigUiState,
                        isWidescreenShown = rom.system != RomSystem.GBA,
                        onConfigUpdate = onRomConfigUpdate,
                    )
                }
                RomDetailsTab.RETRO_ACHIEVEMENTS.tabIndex -> {
                    RomRetroAchievementsUi(
                        modifier = Modifier.fillMaxSize().focusRequester(focusRequester),
                        contentPadding = padding,
                        retroAchievementsUiState = retroAchievementsUiState,
                        onLogin = onRetroAchievementsLogin,
                        onRetryLoad = onRetroAchievementsRetryLoad,
                        onViewAchievement = onViewAchievement,
                    )
                }
            }
        }

        LaunchedEffect(focusRequester) {
            focusRequester.requestFocus()
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewRomScreen() {
    MelonTheme {
        RomDetailsScreen(
            rom = Rom(
                name = "Professor Layton and the Unwound Future",
                developerName = "Nontendo",
                fileName = "layton.nds",
                uri = Uri.EMPTY,
                parentTreeUri = Uri.EMPTY,
                config = RomConfig(),
                lastPlayed = Date(),
                isDsiWareTitle = false,
                retroAchievementsHash = "",
            ),
            romConfigUiState = RomConfigUiState.Ready(
                RomConfigUiModel(
                    layoutName = "Default",
                ),
                RomModsUiModel(),
            ),
            romMetadata = null,
            saveBackupsUiState = SaveBackupsUiState.Ready(emptyList()),
            retroAchievementsUiState = RomRetroAchievementsUiState.LoggedOut(null),
            onNavigateBack = { },
            onLaunchRom = { },
            onRomConfigUpdate = { },
            onModsTabShown = { },
            onRetroAchievementsLogin = { _, _ -> },
            onRetroAchievementsRetryLoad = { },
            onViewAchievement = { },
        )
    }
}