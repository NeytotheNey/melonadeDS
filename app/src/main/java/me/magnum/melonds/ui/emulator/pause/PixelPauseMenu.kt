package me.magnum.melonds.ui.emulator.pause

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.key
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelPalettes
import me.magnum.melonds.ui.common.pixel.PixelTab
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.emulator.PauseMenuOption

private val WIDE_MIN_WIDTH = 440.dp
private const val PANEL_PADDING = 8
private const val SECTION_GAP = 6
private const val TAB_ROW_HEIGHT = 20
private const val TAB_ARROW_WIDTH = 20

/** What the menu's items do; all but the overlay switch and slot delete close the menu, and delete returns the slots after it, null if it failed. */
class PauseMenuActions(
    val onResume: () -> Unit,
    val onOptionSelected: (PauseMenuOption) -> Unit,
    val onSaveToSlot: (SaveStateSlot) -> Unit,
    val onLoadFromSlot: (SaveStateSlot) -> Unit,
    val onPerformanceOverlayChanged: (Boolean) -> Unit,
    val onDeleteSlot: suspend (SaveStateSlot) -> List<SaveStateSlot>?,
    val loadSlots: suspend () -> List<SaveStateSlot>,
)

/** The 16-bit pause menu, filling its host: header, tabs, the open tab's items and the controller hints. The host forwards its keys to [PixelPauseMenuState.handleKey]. */
@Composable
fun PixelPauseMenu(state: PixelPauseMenuState, actions: PauseMenuActions, modifier: Modifier = Modifier) {
    PixelTheme(PixelPalettes.CLASSIC) {
        PauseMenuScreen(state, actions, modifier)
    }
}

@OptIn(ExperimentalComposeUiApi::class)
@Composable
private fun PauseMenuScreen(state: PixelPauseMenuState, actions: PauseMenuActions, modifier: Modifier) {
    // The slots arrive after the menu shows, so opening it never waits on the save folder; leaving the menu cancels the listing
    LaunchedEffect(state) {
        if (state.content.hasSlots) {
            state.onSlotsLoaded(actions.loadSlots())
        }
    }
    // Runs the confirmed delete off the menu's key and click handlers, and cancels it if the menu closes first
    LaunchedEffect(state, state.deleting) {
        val slot = state.deleting ?: return@LaunchedEffect
        var result: List<SaveStateSlot>? = null
        try {
            result = actions.onDeleteSlot(slot)
        } finally {
            // Also when cancelled or failed, so the slot doesn't stay locked
            state.onSlotDeleted(slot, result)
        }
    }
    val screenshots = rememberSlotScreenshots(state.slots)

    Column(
        modifier
            .semantics { testTagsAsResourceId = true }
            .testTag("pause_menu")
            .fillMaxSize()
            .background(PixelTheme.palette.background)
            .blockTouchesBehind()
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .padding(cellsDp(PANEL_PADDING)),
        verticalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP)),
    ) {
        PauseHeader(state.content.title)
        PauseTabRow(state)
        Box(Modifier.weight(1f).fillMaxWidth()) {
            CompositionLocalProvider(LocalPauseMenuFocus provides state.focus) {
                val tab = state.tab
                key(tab) {
                    CompositionLocalProvider(LocalPauseMenuScreen provides tab) {
                        PauseTabBody(tab, state, actions, screenshots)
                    }
                }
            }
        }
        PauseHints(showTabs = state.tabs.size > 1, showDelete = state.tab == PauseMenuTab.STATES && state.pendingDelete == null)
    }
}

/** A clear full-screen layer that takes every touch, over the game's controls on the screen the menu isn't on. */
@Composable
fun PauseMenuTouchBlocker() {
    Box(Modifier.fillMaxSize().blockTouchesBehind())
}

// Takes every touch the menu's items don't, so nothing reaches the game's controls underneath
private fun Modifier.blockTouchesBehind(): Modifier = pointerInput(Unit) {
    awaitPointerEventScope {
        while (true) {
            awaitPointerEvent()
        }
    }
}

@Composable
private fun PauseHeader(title: String?) {
    val palette = PixelTheme.palette
    val typography = PixelTheme.typography
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(6))) {
        PixelText(stringResource(R.string.pause_menu_paused), style = typography.caps, ink = PixelInk(palette.focus, null), maxLines = 1)
        PixelText(title ?: stringResource(R.string.pause_menu_firmware), style = typography.title, maxLines = 1)
    }
}

@Composable
private fun PauseTabRow(state: PixelPauseMenuState) {
    Row(
        Modifier.fillMaxWidth().height(cellsDp(pixelTileCells(TAB_ROW_HEIGHT, PixelTheme.typography.body))),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(cellsDp(5)),
    ) {
        TabArrow('L', stringResource(R.string.pause_menu_previous_tab), "pause_tab_prev") { state.switchTab(-1) }
        state.tabs.forEach { tab ->
            PixelTab(
                text = stringResource(tab.label),
                selected = tab == state.tab,
                onClick = { state.openTab(tab) },
                modifier = Modifier.testTag(tab.tag).focusProperties { canFocus = false }.weight(1f).fillMaxHeight(),
            )
        }
        TabArrow('R', stringResource(R.string.pause_menu_next_tab), "pause_tab_next") { state.switchTab(1) }
    }
}

@Composable
private fun TabArrow(letter: Char, description: String, tag: String, onClick: () -> Unit) {
    PixelButton(
        onClick = onClick,
        modifier = Modifier
            .testTag(tag)
            .focusProperties { canFocus = false }
            .semantics { contentDescription = description }
            .width(cellsDp(TAB_ARROW_WIDTH))
            .fillMaxHeight(),
    ) {
        PixelIconImage(PixelIcons.LETTERS.getValue(letter))
    }
}

@Composable
private fun PauseTabBody(tab: PauseMenuTab, state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>) {
    BoxWithConstraints {
        val wide = maxWidth >= WIDE_MIN_WIDTH
        Column(
            Modifier.fillMaxWidth().verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP)),
        ) {
            when (tab) {
                PauseMenuTab.GAME -> GameTab(state, actions, screenshots, wide)
                PauseMenuTab.STATES -> StatesTab(state, actions, screenshots, wide)
                PauseMenuTab.TOOLS -> ToolsTab(state, actions)
                PauseMenuTab.SYSTEM -> SystemTab(state, actions)
            }
        }
    }
}
