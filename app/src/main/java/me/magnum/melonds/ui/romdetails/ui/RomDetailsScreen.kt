package me.magnum.melonds.ui.romdetails.ui

import android.net.Uri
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
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.romdetails.RomDetailsKeys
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
    keys: RomDetailsKeys,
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
    val inputModeManager = LocalInputModeManager.current
    val tabSlide = remember { TabSlide() }
    val navigateToTab = remember(coroutineScope, pagerState, inputModeManager) {
        { tab: RomDetailsTab, isByKey: Boolean ->
            // The pager wouldn't stop a slide that hasn't moved yet when it's sent back to where it is
            tabSlide.job?.cancel()
            tabSlide.page = tab.tabIndex
            tabSlide.job = coroutineScope.launch {
                pagerState.animateScrollToPage(tab.tabIndex)
                // L and R don't end touch mode on their own, and doing it sooner would put the focus on the back button meanwhile
                if (isByKey) inputModeManager.requestInputMode(InputMode.Keyboard)
                pageFocusRequesters[tab.tabIndex].requestFocus()
            }
        }
    }
    val stepTab = { step: Int, isByKey: Boolean ->
        val page = if (tabSlide.job?.isActive == true) tabSlide.page else pagerState.currentPage
        val tab = RomDetailsTab.entries.getOrNull(page + step)
        if (tab != null) navigateToTab(tab, isByKey)
        tab != null
    }

    // Settled, so swiping past the tab doesn't count
    LaunchedEffect(pagerState.settledPage) {
        if (pagerState.settledPage == RomDetailsTab.MODS.tabIndex) {
            onModsTabShown()
        }
    }

    RomDetailsKeysEffect(
        keys = keys,
        onLaunch = { onLaunchRom(rom) },
        onStepTab = { stepTab(it, true) },
    )

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(TerminalTheme.colors.ground),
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
            onTabStep = { stepTab(it, false) },
            onTabClicked = { navigateToTab(it, false) },
        )

        val padding = WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom).asPaddingValues()
        HorizontalPager(
            modifier = Modifier.weight(1f).fillMaxWidth(),
            state = pagerState,
        ) {
            val focusRequester = pageFocusRequesters[it]
            var hasFocus by remember { mutableStateOf(false) }
            val pageModifier = Modifier.fillMaxSize().onFocusChanged { state -> hasFocus = state.hasFocus }.focusRequester(focusRequester)
            val isLoading = if (it == RomDetailsTab.RETRO_ACHIEVEMENTS.tabIndex) retroAchievementsUiState is RomRetroAchievementsUiState.Loading else romConfigUiState is RomConfigUiState.Loading
            // Else the focus would go to the back button, but on a page the player has left this would scroll back to it
            val hadFocus = remember(isLoading) { hasFocus }
            LaunchedEffect(isLoading) {
                if (hadFocus && pagerState.targetPage == it) focusRequester.requestFocus()
            }
            when (it) {
                RomDetailsTab.CONFIG.tabIndex -> {
                    RomConfigUi(
                        modifier = pageModifier,
                        contentPadding = padding,
                        rom = rom,
                        romConfigUiState = romConfigUiState,
                        saveBackupsUiState = saveBackupsUiState,
                        onConfigUpdate = onRomConfigUpdate,
                    )
                }
                RomDetailsTab.MODS.tabIndex -> {
                    RomModsUi(
                        modifier = pageModifier,
                        contentPadding = padding,
                        romConfigUiState = romConfigUiState,
                        isWidescreenShown = rom.system != RomSystem.GBA,
                        onConfigUpdate = onRomConfigUpdate,
                    )
                }
                RomDetailsTab.RETRO_ACHIEVEMENTS.tabIndex -> {
                    RomRetroAchievementsUi(
                        modifier = pageModifier,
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

/** The slide to the tab last asked for, as the pager's own target is late at its start and stale after a touch stops it. */
private class TabSlide {
    var job: Job? = null
    var page = 0
}

@Composable
private fun RomDetailsKeysEffect(keys: RomDetailsKeys, onLaunch: () -> Unit, onStepTab: (Int) -> Boolean) {
    SideEffect {
        keys.onLaunch = onLaunch
        keys.onStepTab = onStepTab
    }
    DisposableEffect(keys) {
        onDispose {
            keys.onLaunch = null
            keys.onStepTab = null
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
            keys = remember { RomDetailsKeys() },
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
