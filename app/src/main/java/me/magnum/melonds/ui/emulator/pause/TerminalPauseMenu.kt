package me.magnum.melonds.ui.emulator.pause

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.key
import androidx.compose.runtime.remember
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.testTagsAsResourceId
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.pixel.blockTouchesBehind
import me.magnum.melonds.ui.common.terminal.ShearedTitle
import me.magnum.melonds.ui.common.terminal.TerminalHints
import me.magnum.melonds.ui.common.terminal.TerminalSegment
import me.magnum.melonds.ui.common.terminal.TerminalTabRow
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.emulator.multiplayer.MultiplayerController
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps

/** What the menu's items do; all close it but the overlay switch, slot delete and options that return to it, and delete returns the slots after it, null if it failed. */
class PauseMenuActions(
    val onResume: () -> Unit,
    val onOptionSelected: (PauseMenuOption) -> Unit,
    val onSaveToSlot: (SaveStateSlot) -> Unit,
    val onLoadFromSlot: (SaveStateSlot) -> Unit,
    val onPerformanceOverlayChanged: (Boolean) -> Unit,
    val onDeleteSlot: suspend (SaveStateSlot) -> List<SaveStateSlot>?,
    val loadSlots: suspend () -> List<SaveStateSlot>,
    val multiplayer: MultiplayerController,
)

/** The pause menu in the Terminal look, filling its host, which forwards its keys to [PauseMenuState.handleKey]; [dimWhileCovered] is for a display that shows nothing else meanwhile. */
@Composable
fun TerminalPauseMenu(state: PauseMenuState, actions: PauseMenuActions, modifier: Modifier = Modifier, dimWhileCovered: Boolean = false) {
    TerminalTheme(state.dark, state.style) {
        PauseMenuScreen(state, actions, modifier)
        if (state.isCovered) {
            val scrim = if (dimWhileCovered) TerminalTheme.colors.ground.copy(alpha = 0.6f) else Color.Transparent
            Box(Modifier.fillMaxSize().background(scrim).blockTouchesBehind())
        }
    }
}

@OptIn(ExperimentalComposeUiApi::class)
@Composable
private fun PauseMenuScreen(state: PauseMenuState, actions: PauseMenuActions, modifier: Modifier) {
    // The slots arrive after the menu shows, so opening it never waits on the save folder; leaving the menu cancels the listing
    LaunchedEffect(state, state.slotListing) {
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
    LaunchedEffect(state, state.content) { state.ensureFocus() }
    val screenshots = rememberSlotScreenshots(state.slots)

    BoxWithConstraints(
        modifier
            .semantics { testTagsAsResourceId = true }
            .testTag("pause_menu")
            .fillMaxSize()
            .background(TerminalTheme.colors.ground)
            .blockTouchesBehind(),
    ) {
        val insets = safeInsets()
        val width = maxWidth - insets.start - insets.end
        val height = maxHeight - insets.top - insets.bottom
        val layout = remember(width, height) { pauseMenuLayout(width, height) }

        // The frame runs on under a cutout, to the edge of the display
        val frameSize = if (layout.sideBySide) {
            Modifier.width(insets.start + layout.frameExtent).fillMaxHeight()
        } else {
            Modifier.fillMaxWidth().height(insets.top + layout.frameExtent)
        }
        FrozenFrame(state.frozenScreens, stacked = layout.sideBySide, frameSize)
        ShearedTitle(
            stringResource(R.string.pause_menu_paused),
            layout.titleOffset,
            Modifier.padding(start = insets.start + layout.titleStart, top = insets.top + layout.titleTop, end = insets.end),
            size = layout.titleSize,
        )
        Column(
            Modifier.fillMaxSize().padding(top = insets.top + layout.bodyTop, bottom = insets.bottom + layout.gap),
            verticalArrangement = Arrangement.spacedBy(layout.gap),
        ) {
            val sides = Modifier.padding(start = insets.start + layout.bodyStart, end = insets.end + layout.bodyEnd)
            PauseHeader(state.content, sides)
            val barWidth = width - layout.bodyStart - layout.bodyEnd
            val fontScale = LocalDensity.current.fontScale
            val longestTab = state.tabs.maxOf { stringResource(it.label).length }
            // Set here, since Compose never sees the menu's keys and so can't tell that they are in use
            val showSteps = layout.sideBySide && tabStepsFit(barWidth, state.tabs.size, longestTab, fontScale)
            PauseTabRow(state, showSteps, sides)
            Box(Modifier.weight(1f).fillMaxWidth()) {
                CompositionLocalProvider(LocalPauseMenuFocus provides state.focus) {
                    val tab = state.tab
                    key(tab) {
                        CompositionLocalProvider(LocalPauseMenuScreen provides tab) {
                            PauseTabBody(tab, state, actions, screenshots, layout, insets)
                        }
                    }
                }
            }
            if (layout.sideBySide) {
                val hints = pauseHints(showTabs = state.tabs.size > 1, showDelete = state.canDeleteFocusedSlot)
                // Resume carries its START chip, and the L and R boxes stand beside the tabs
                val spare = if (showSteps) listOf("START", "L R") else listOf("START")
                // The menu gets its keys from the activity, so whether Compose saw one says nothing here
                TerminalHints(fitHints(hints, spare, barWidth, fontScale), sides, visible = true)
            }
        }
    }
}

/** A clear full-screen layer that takes every touch, over the game's controls on the screen the menu isn't on. */
@Composable
fun PauseMenuTouchBlocker() {
    Box(Modifier.fillMaxSize().blockTouchesBehind())
}

private class SafeInsets(val start: Dp, val top: Dp, val end: Dp, val bottom: Dp)

@Composable
private fun safeInsets(): SafeInsets {
    val padding = WindowInsets.safeDrawing.asPaddingValues()
    val direction = LocalLayoutDirection.current
    return SafeInsets(padding.calculateStartPadding(direction), padding.calculateTopPadding(), padding.calculateEndPadding(direction), padding.calculateBottomPadding())
}

@Composable
private fun PauseHeader(content: PauseMenuContent, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val style = TerminalTheme.typography.mono13.spaced()
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        TerminalText((content.title ?: stringResource(R.string.pause_menu_firmware)).terminalCaps(), Modifier.weight(1f), style, colors.ink, maxLines = 1)
        when (content.system) {
            RomSystem.DS -> TerminalText(stringResource(R.string.rom_system_ds), style = style, color = colors.dsTag, maxLines = 1)
            RomSystem.GBA -> TerminalText(stringResource(R.string.rom_system_gba), style = style, color = colors.gbaTag, maxLines = 1)
            null -> Unit
        }
    }
}

@Composable
private fun PauseTabRow(state: PauseMenuState, showSteps: Boolean, modifier: Modifier) {
    TerminalTabRow("pause_tab_prev", "pause_tab_next", onStep = state::switchTab, modifier, showSteps) {
        state.tabs.forEach { tab ->
            TerminalSegment(
                text = stringResource(tab.label),
                selected = tab == state.tab,
                onClick = { state.openTab(tab) },
                modifier = Modifier.testTag(tab.tag).focusProperties { canFocus = false }.weight(1f),
            )
        }
    }
}

@Composable
private fun PauseTabBody(
    tab: PauseMenuTab,
    state: PauseMenuState,
    actions: PauseMenuActions,
    screenshots: Map<Int, ImageBitmap>,
    layout: PauseMenuLayout,
    insets: SafeInsets,
) {
    val start = insets.start + layout.bodyStart
    val end = insets.end + layout.bodyEnd
    // Resume reaches over the frame, or to the display's edge under it, so it scrolls in a wider box than the rest
    val resumeStart = start - layout.resumeOverlap
    val resumeEnd = if (layout.sideBySide) end else 0.dp
    BoxWithConstraints(Modifier.fillMaxSize().padding(start = resumeStart, end = resumeEnd)) {
        val sides = Modifier.padding(start = start - resumeStart, end = end - resumeEnd)
        val room = TabRoom(maxWidth - (start - resumeStart) - (end - resumeEnd), maxHeight)
        val tabScroll = rememberScrollState()
        // A question starts at its top, however far the tab under it was scrolled
        val scroll = if (state.isConfirming) rememberScrollState() else tabScroll
        val rowHeight = if (layout.sideBySide) fitMenuRow(layout.rowHeight, maxHeight) else layout.rowHeight
        Column(Modifier.fillMaxWidth().steppedScrollEdges(scroll).verticalScroll(scroll), verticalArrangement = Arrangement.spacedBy(TAB_GAP)) {
            val slotQuestion = state.slotQuestion
            if (slotQuestion != null) {
                SlotConfirm(state, slotQuestion, actions, screenshots, room, sides)
            } else when (tab) {
                PauseMenuTab.GAME -> GameTab(state, actions, screenshots, layout, room, sides)
                PauseMenuTab.STATES -> StatesTab(state, actions, screenshots, room, sides)
                PauseMenuTab.TOOLS -> ToolsTab(state, actions, rowHeight, sides)
                PauseMenuTab.SYSTEM -> SystemTab(state, actions, rowHeight, sides)
            }
        }
    }
}
