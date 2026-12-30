package me.magnum.melonds.ui.emulator.pause

import kotlinx.coroutines.CoroutineScope
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.retroachievements.fakeOf
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.PauseMenu
import me.magnum.melonds.ui.emulator.multiplayer.MultiplayerController
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.coroutines.EmptyCoroutineContext

class PauseMenuStateTest {

    private fun menu(options: List<PauseMenuOption> = RomPauseMenuOption.entries, overlay: Boolean? = false) = PauseMenu("Game", options, overlay, RomSystem.DS)

    private fun state(menu: PauseMenu = menu()) = PauseMenuState(menu, TerminalStyle(), dark = true)

    private fun actions(onOptionSelected: (PauseMenuOption) -> Unit = {}, onSaveToSlot: (SaveStateSlot) -> Unit = {}, onLoadFromSlot: (SaveStateSlot) -> Unit = {}) =
        PauseMenuActions({}, onOptionSelected, onSaveToSlot, onLoadFromSlot, {}, { null }, { emptyList() }, MultiplayerController(fakeOf(), fakeOf(), CoroutineScope(EmptyCoroutineContext)))

    @Test
    fun onlyWhatOpensAScreenOrADialogReturnsToTheMenu() {
        val returning = RomPauseMenuOption.entries.filter { it.returnsToMenu }

        assertEquals(
            listOf(RomPauseMenuOption.SETTINGS, RomPauseMenuOption.GAME_SETTINGS, RomPauseMenuOption.CHEATS, RomPauseMenuOption.MODS, RomPauseMenuOption.VIEW_ACHIEVEMENTS),
            returning,
        )
        assertEquals(listOf(FirmwarePauseMenuOption.SETTINGS), FirmwarePauseMenuOption.entries.filter { it.returnsToMenu })
    }

    @Test
    fun aRefreshKeepsTheTabAndTheFocus() {
        val state = state()
        state.openTab(PauseMenuTab.SYSTEM, "pause_settings")
        assertTrue(state.cover())
        state.uncover()

        state.refresh(menu(overlay = true))

        assertEquals(PauseMenuTab.SYSTEM, state.tab)
        assertEquals("pause_settings", state.focus.focused)
        assertEquals(true, state.isPerformanceOverlayEnabled)
        assertEquals(1, state.slotListing)
    }

    @Test
    fun aSecondOptionCannotOpenOverTheFirst() {
        val state = state()

        assertTrue(state.cover())
        assertFalse(state.cover())
        state.uncover()
        assertFalse(state.isCovered)
        assertTrue(state.cover())
    }

    @Test
    fun aRefreshLeavesATabThatIsGone() {
        val state = state()
        state.openTab(PauseMenuTab.TOOLS, "pause_mods")

        state.refresh(menu(listOf(RomPauseMenuOption.SETTINGS), overlay = null))

        assertEquals(PauseMenuTab.GAME, state.tab)
        assertEquals(PauseMenuState.TAG_RESUME, state.focus.focused)
    }

    @Test
    fun hardcoreModeTakesLoadModeAway() {
        val state = state()
        state.onSlotsLoaded(listOf(SaveStateSlot(0, false, null, null)))
        state.openStates(SaveStateMode.LOAD, "pause_slot_0")
        assertEquals(SaveStateMode.LOAD, state.mode)

        state.refresh(menu(RomPauseMenuOption.entries - RomPauseMenuOption.LOAD_STATE))

        assertEquals(SaveStateMode.SAVE, state.mode)
        assertEquals(PauseMenuTab.STATES, state.tab)
        assertFalse(state.canLoad)
    }

    @Test
    fun theFocusMovesOnWhenItsItemIsGone() {
        val state = state()
        state.openTab(PauseMenuTab.TOOLS, "pause_mods")
        val mods = state.focus.register("pause_mods", PauseMenuTab.TOOLS) {}
        state.focus.register("pause_achievements", PauseMenuTab.TOOLS) {}
        state.ensureFocus()
        assertEquals("pause_mods", state.focus.focused)

        state.refresh(menu(RomPauseMenuOption.entries - RomPauseMenuOption.MODS))
        state.focus.unregister("pause_mods", mods)
        state.ensureFocus()

        assertEquals("pause_achievements", state.focus.focused)
    }

    @Test
    fun aResetOnlyHappensOnceConfirmed() {
        val picked = mutableListOf<PauseMenuOption>()
        val actions = actions(onOptionSelected = { picked += it })
        val state = state()
        state.requestReset()
        assertFalse(state.isResetPending)

        state.openTab(PauseMenuTab.SYSTEM, PauseMenuState.TAG_RESET)
        state.requestReset()
        assertEquals(PauseMenuState.TAG_CONFIRM_CANCEL, state.focus.focused)
        assertTrue(state.back())
        state.confirmReset(actions)
        assertEquals(PauseMenuTab.SYSTEM, state.tab)
        assertEquals(PauseMenuState.TAG_RESET, state.focus.focused)
        assertEquals(emptyList<PauseMenuOption>(), picked)

        state.requestReset()
        state.openTab(PauseMenuTab.GAME)
        assertFalse(state.isResetPending)

        state.openTab(PauseMenuTab.SYSTEM)
        state.requestReset()
        state.confirmReset(actions)
        state.confirmReset(actions)
        assertEquals(listOf<PauseMenuOption>(RomPauseMenuOption.RESET), picked)
    }

    @Test
    fun aUsedSlotIsOnlySavedOverOrLoadedOnceConfirmed() {
        val used = SaveStateSlot(1, true, null, null)
        for (mode in SaveStateMode.entries) {
            val done = mutableListOf<Pair<SaveStateMode, SaveStateSlot>>()
            val actions = actions(onSaveToSlot = { done += SaveStateMode.SAVE to it }, onLoadFromSlot = { done += SaveStateMode.LOAD to it })
            val state = state()
            state.onSlotsLoaded(listOf(SaveStateSlot(0, false, null, null), used))
            state.openStates(mode, "pause_slot_1")

            state.useSlot(used, mode, "pause_slot_1", actions)
            assertEquals(PauseMenuState.TAG_CONFIRM, state.focus.focused)
            assertTrue(state.back())
            state.confirmSlot(actions)
            assertEquals(PauseMenuTab.STATES, state.tab)
            assertEquals("pause_slot_1", state.focus.focused)

            state.useSlot(used, mode, "pause_slot_1", actions)
            state.openTab(PauseMenuTab.GAME)
            assertEquals(null, state.slotQuestion)
            assertEquals(emptyList<Pair<SaveStateMode, SaveStateSlot>>(), done)

            state.useSlot(used, mode, "pause_quick_0", actions)
            state.confirmSlot(actions)
            state.confirmSlot(actions)
            assertEquals(listOf(mode to used), done)
            assertEquals("pause_quick_0", state.focus.focused)
        }
    }

    @Test
    fun anEmptySlotIsSavedToAtOnceAndNeverLoaded() {
        val saved = mutableListOf<SaveStateSlot>()
        val loaded = mutableListOf<SaveStateSlot>()
        val actions = actions(onSaveToSlot = { saved += it }, onLoadFromSlot = { loaded += it })
        val empty = SaveStateSlot(0, false, null, null)
        val state = state()
        state.onSlotsLoaded(listOf(empty))

        state.useSlot(empty, SaveStateMode.LOAD, "pause_slot_0", actions)
        state.useSlot(empty, SaveStateMode.SAVE, "pause_slot_0", actions)

        assertEquals(null, state.slotQuestion)
        assertEquals(listOf(empty), saved)
        assertEquals(emptyList<SaveStateSlot>(), loaded)
    }

    @Test
    fun theMenuKeepsTheGamePausedUnderWhatItOpens() {
        var cleared = 0
        val overlays = EmulatorOverlayTracker(onOverlaysCleared = { cleared++ }, onOverlaysPresent = {})
        overlays.addActiveOverlay(EmulatorOverlay.PAUSE_MENU)
        overlays.addActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)
        assertFalse(overlays.isOnlyActiveOverlay(EmulatorOverlay.PAUSE_MENU))

        overlays.removeActiveOverlay(EmulatorOverlay.LUA_SCRIPTS_DIALOG)

        assertTrue(overlays.isOnlyActiveOverlay(EmulatorOverlay.PAUSE_MENU))
        assertEquals(0, cleared)
        overlays.removeActiveOverlay(EmulatorOverlay.PAUSE_MENU)
        assertFalse(overlays.isOnlyActiveOverlay(EmulatorOverlay.PAUSE_MENU))
        assertEquals(1, cleared)
    }

    @Test
    fun backLeavesTheMultiplayerPageStepByStep() {
        val state = state()
        state.openTab(PauseMenuTab.TOOLS)
        state.openMultiplayer(MultiplayerStep.START)
        state.openMultiplayer(MultiplayerStep.JOIN)
        state.openMultiplayer(MultiplayerStep.ADDRESS)

        assertTrue(state.back())
        assertEquals(MultiplayerStep.JOIN, state.multiplayerStep)
        assertTrue(state.back())
        assertEquals(MultiplayerStep.START, state.multiplayerStep)
        assertTrue(state.back())
        assertEquals(null, state.multiplayerStep)
        assertEquals(PauseMenuTab.TOOLS, state.tab)
        assertEquals(PauseMenuState.TAG_MULTIPLAYER, state.focus.focused)
    }

    @Test
    fun aTabSwitchClosesTheMultiplayerPage() {
        val state = state()
        state.openMultiplayer(MultiplayerStep.START)
        assertEquals(null, state.multiplayerStep)

        state.openTab(PauseMenuTab.TOOLS)
        state.openMultiplayer(MultiplayerStep.START)
        state.switchTab(1)
        state.switchTab(-1)

        assertEquals(PauseMenuTab.TOOLS, state.tab)
        assertEquals(null, state.multiplayerStep)
    }

    @Test
    fun aTapOnTheOpenToolsTabClosesTheMultiplayerPage() {
        val state = state()
        state.openTab(PauseMenuTab.TOOLS)
        state.openMultiplayer(MultiplayerStep.JOIN)

        state.openTab(PauseMenuTab.TOOLS)

        assertEquals(null, state.multiplayerStep)
    }
}
