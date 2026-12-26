package me.magnum.melonds.ui.romdetails.ui

import android.net.Uri
import android.view.KeyEvent
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.ui.common.CarriedOverKeyFilter
import me.magnum.melonds.ui.common.KeyClickDetector
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.romdetails.model.RomConfigUiModel
import me.magnum.melonds.ui.romdetails.model.RomConfigUiState
import me.magnum.melonds.ui.romdetails.model.RomConfigUpdateEvent
import me.magnum.melonds.ui.romdetails.model.RomDetailsTab
import me.magnum.melonds.ui.romdetails.model.RomModsUiModel
import me.magnum.melonds.ui.romdetails.model.RomRetroAchievementsUiState
import me.magnum.melonds.ui.romdetails.model.SaveBackupsUiState
import me.magnum.melonds.ui.theme.MelonTheme
import me.magnum.rcheevosapi.model.RAAchievement
import java.util.Date

// Longer rows would leave a value far from its title
private val PAGE_WIDTH = 860.dp

/** The width of what a page shows, whose scrolling goes from edge to edge. */
internal fun Modifier.pageWidth(): Modifier = widthIn(max = PAGE_WIDTH).fillMaxWidth()

@Composable
fun RomDetailsScreen(
    rom: Rom,
    art: GameArtSource,
    romMetadata: RomLibraryMetadata?,
    downloadsCovers: Boolean,
    romConfigUiState: RomConfigUiState,
    saveBackupsUiState: SaveBackupsUiState,
    retroAchievementsUiState: RomRetroAchievementsUiState,
    isOpenedFromGame: Boolean,
    onNavigateBack: () -> Unit,
    onLaunchRom: (Rom) -> Unit,
    onRomConfigUpdate: (RomConfigUpdateEvent) -> Unit,
    onModsTabShown: () -> Unit,
    onRetroAchievementsLogin: (username: String, password: String) -> Unit,
    onRetroAchievementsRetryLoad: () -> Unit,
    onViewAchievement: (RAAchievement) -> Unit,
) {
    val pagerState = rememberPagerState(
        initialPage = RomDetailsTab.CONFIG.tabIndex,
        pageCount = { RomDetailsTab.entries.size },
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
    val startClickDetector = remember { KeyClickDetector() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(TerminalTheme.colors.ground)
            .onPreviewKeyEvent {
                val nativeEvent = it.nativeKeyEvent
                if (carriedOverKeyFilter.shouldIgnore(nativeEvent.keyCode, nativeEvent.action == KeyEvent.ACTION_DOWN, nativeEvent.repeatCount)) {
                    return@onPreviewKeyEvent true
                }

                if (it.key == Key.ButtonStart) {
                    // On the release, or the game this opens would get the rest of the press
                    if (startClickDetector.onKey(nativeEvent.action == KeyEvent.ACTION_DOWN, nativeEvent.repeatCount, nativeEvent.isCanceled)) {
                        onLaunchRom(rom)
                    }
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
                            if (pagerState.currentPage < RomDetailsTab.entries.size - 1) {
                                navigateToTab(RomDetailsTab.entries[pagerState.currentPage + 1])
                                return@onPreviewKeyEvent true
                            }
                        }
                    }
                }
                false
            },
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        RomHeaderUi(
            modifier = Modifier.pageWidth(),
            rom = rom,
            metadata = romMetadata,
            downloadsCovers = downloadsCovers,
            art = art,
            pagerState = pagerState,
            initialFocusRequester = focusRequester,
            isOpenedFromGame = isOpenedFromGame,
            onLaunchRom = { onLaunchRom(rom) },
            onNavigateBack = onNavigateBack,
            onTabClicked = navigateToTab,
        )

        val padding = WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom).asPaddingValues()
        HorizontalPager(
            modifier = Modifier.weight(1f).fillMaxWidth(),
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
                        // In the light theme a game's tint is too pale for bars on the ground
                        barColor = if (TerminalTheme.colors.dark) rememberTint(rom, art, TerminalTheme.colors.dim).value else TerminalTheme.colors.ink,
                        onLogin = onRetroAchievementsLogin,
                        onRetryLoad = onRetroAchievementsRetryLoad,
                        onViewAchievement = onViewAchievement,
                    )
                }
            }
        }
    }

    LaunchedEffect(focusRequester) {
        focusRequester.requestFocus()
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
            art = GameArtSource.Preview,
            romConfigUiState = RomConfigUiState.Ready(
                RomConfigUiModel(
                    layoutName = "Default",
                ),
                RomModsUiModel(),
            ),
            romMetadata = null,
            downloadsCovers = true,
            saveBackupsUiState = SaveBackupsUiState.Ready(emptyList()),
            retroAchievementsUiState = RomRetroAchievementsUiState.LoggedOut(null),
            isOpenedFromGame = false,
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
