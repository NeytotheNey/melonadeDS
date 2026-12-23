package me.magnum.melonds.ui.romdetails.ui

import android.net.Uri
import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.pager.PagerState
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material3.Button
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.RomArtThumbnail
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.preference.SETTING_ROW_PADDING
import me.magnum.melonds.ui.common.terminal.PlayButton
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW_BACK
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalSegment
import me.magnum.melonds.ui.common.terminal.TerminalTabRow
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalKeysInUse
import me.magnum.melonds.ui.romdetails.model.RomDetailsTab
import me.magnum.melonds.ui.theme.MelonTheme
import java.util.Date

private val WIDE_MIN_WIDTH = 520.dp
private val LOW_MAX_HEIGHT = 560.dp
private val ART_WIDTH = 60.dp
private val ART_HEIGHT = 67.dp
private val PLAY_WIDTH = 160.dp
private val PLAY_HEIGHT = 67.dp

/** The game with its art and PLAY, over the tabs; a narrow window has PLAY under the game. */
@Composable
fun RomHeaderUi(
    modifier: Modifier,
    rom: Rom,
    metadata: RomLibraryMetadata?,
    art: GameArtSource,
    pagerState: PagerState,
    initialFocusRequester: FocusRequester,
    isOpenedFromGame: Boolean,
    onLaunchRom: () -> Unit,
    onNavigateBack: () -> Unit,
    onTabClicked: (RomDetailsTab) -> Unit,
) {
    val window = LocalWindowInfo.current.containerDpSize
    val isWide = window.width >= WIDE_MIN_WIDTH
    val gap = if (window.height < LOW_MAX_HEIGHT) 8.dp else 12.dp
    val playButton = @Composable { playModifier: Modifier ->
        HeaderPlayButton(rom, art, onLaunchRom, playModifier.height(PLAY_HEIGHT).focusRequester(initialFocusRequester))
    }

    Column(
        modifier = modifier
            .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Top))
            .padding(horizontal = SETTING_ROW_PADDING, vertical = gap),
        verticalArrangement = Arrangement.spacedBy(gap),
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(14.dp), verticalAlignment = Alignment.CenterVertically) {
            BackBox(onNavigateBack)
            HeaderArt(rom, metadata, art)
            HeaderTexts(rom, metadata, detailsMaxLines = if (isWide) 1 else 2, Modifier.weight(1f))
            if (isWide) playButton(Modifier.width(PLAY_WIDTH))
        }
        if (!isWide) playButton(Modifier.fillMaxWidth())

        if (isOpenedFromGame) {
            TerminalText(
                // A GBA game has no microphone setting
                stringResource(if (rom.system == RomSystem.GBA) R.string.game_settings_during_gba_game else R.string.game_settings_during_game),
                style = TerminalTheme.typography.mono12,
                color = TerminalTheme.colors.dim,
            )
        }

        HeaderTabs(pagerState.currentPage, isWide, onTabClicked)
    }
}

@Composable
private fun BackBox(onNavigateBack: () -> Unit) {
    val focus = rememberPixelFocus()
    val back = stringResource(R.string.pixel_hint_back)
    TerminalBoxButton(
        text = TERMINAL_ARROW_BACK,
        onClick = onNavigateBack,
        modifier = focus.modifier.clearAndSetSemantics {
            contentDescription = back
            role = Role.Button
            onClick {
                onNavigateBack()
                true
            }
        },
        focused = focus.showsRing,
        compact = true,
    )
}

@Composable
private fun HeaderArt(rom: Rom, metadata: RomLibraryMetadata?, art: GameArtSource) {
    val colors = TerminalTheme.colors
    val modifier = Modifier.size(ART_WIDTH, ART_HEIGHT)
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    val ink = if (colors.dark) tint.value else colors.ink
    RomArtThumbnail(metadata ?: RomLibraryMetadata(), ink, modifier) { artModifier ->
        Box(artModifier.drawBehind { if (!colors.dark) drawRect(tint.value) }.padding(4.dp)) {
            GameEmblem(rom, titleOf(rom, metadata), art, ink, Modifier.fillMaxSize())
        }
    }
}

@Composable
private fun HeaderTexts(rom: Rom, metadata: RomLibraryMetadata?, detailsMaxLines: Int, modifier: Modifier) {
    val colors = TerminalTheme.colors
    Column(modifier) {
        TerminalText(titleOf(rom, metadata), Modifier.semantics { heading() }, TerminalTheme.typography.title, colors.ink, maxLines = 2)
        metadata?.details()?.let {
            TerminalText(it, style = TerminalTheme.typography.mono12, color = colors.dim, maxLines = detailsMaxLines)
        }
    }
}

private fun titleOf(rom: Rom, metadata: RomLibraryMetadata?): String = metadata?.displayTitle(rom) ?: rom.config.customName ?: rom.name

@Composable
private fun HeaderPlayButton(rom: Rom, art: GameArtSource, onLaunchRom: () -> Unit, modifier: Modifier) {
    val focus = rememberPixelFocus()
    val tint by rememberTint(rom, art, TerminalTheme.colors.dim)
    PlayButton(stringResource(R.string.play), tint, onLaunchRom, modifier.then(focus.modifier), focused = focus.showsRing, size = PLAY_HEIGHT)
}

@Composable
private fun HeaderTabs(currentPage: Int, isWide: Boolean, onTabClicked: (RomDetailsTab) -> Unit) {
    TerminalTabRow(
        previousTag = "game_settings_tab_previous",
        nextTag = "game_settings_tab_next",
        onStep = { step -> RomDetailsTab.entries.getOrNull(currentPage + step)?.let(onTabClicked) },
        modifier = Modifier.selectableGroup(),
        // A narrow row needs its width for the names; L and R still work
        showSteps = isWide && terminalKeysInUse(),
    ) {
        RomDetailsTab.entries.forEach { tab ->
            val focus = rememberPixelFocus()
            val text = stringResource(tab.label(isWide))
            TerminalSegment(
                text = text,
                selected = tab.tabIndex == currentPage,
                onClick = { onTabClicked(tab) },
                // Longer names get more room
                modifier = Modifier.weight(text.length + 2f).then(focus.modifier),
                focused = focus.showsRing,
            )
        }
    }
}

@StringRes
private fun RomDetailsTab.label(isWide: Boolean): Int = when (this) {
    RomDetailsTab.CONFIG -> if (isWide) R.string.rom_details_configuration_tab else R.string.terminal_details_config
    RomDetailsTab.MODS -> R.string.label_rom_config_mods
    RomDetailsTab.RETRO_ACHIEVEMENTS -> if (isWide) R.string.retro_achievements_tab else R.string.rom_sheet_fact_achievements
}

@MelonPreviewSet
@Preview(name = "Landscape", device = "spec:width=411dp,height=600dp,orientation=landscape,dpi=420")
@Composable
private fun PreviewRomHeaderUi() {
    MelonTheme {
        val pagerState = rememberPagerState(
            initialPage = RomDetailsTab.CONFIG.tabIndex,
            pageCount = { RomDetailsTab.entries.size },
        )
        val coroutineScope = rememberCoroutineScope()

        RomHeaderUi(
            modifier = Modifier.fillMaxWidth(),
            rom = Rom(
                name = "Professor Layton and the Lost Future",
                developerName = "Nontendo",
                fileName = "layton.nds",
                uri = Uri.EMPTY,
                parentTreeUri = Uri.EMPTY,
                config = RomConfig(customName = "Layton Custom"),
                lastPlayed = Date(),
                isDsiWareTitle = false,
                retroAchievementsHash = "",
            ),
            metadata = RomLibraryMetadata(publisher = "Nontendo", developer = "Level 6", genre = "Puzzle", releaseYear = 2008),
            art = GameArtSource.Preview,
            pagerState = pagerState,
            initialFocusRequester = remember { FocusRequester() },
            isOpenedFromGame = true,
            onLaunchRom = { },
            onNavigateBack = { }
        ) {
            coroutineScope.launch {
                pagerState.scrollToPage(it.tabIndex)
            }
        }
    }
}
