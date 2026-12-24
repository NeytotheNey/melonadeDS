package me.magnum.melonds.ui.emulator.pause

import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.emulator.component.EmulatorOverlayTracker
import me.magnum.melonds.ui.emulator.model.EmulatorOverlay
import me.magnum.melonds.ui.emulator.model.PauseMenu
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PauseMenuStateTest {

    private fun menu(options: List<PauseMenuOption> = RomPauseMenuOption.entries, overlay: Boolean? = false) = PauseMenu("Game", options, overlay, RomSystem.DS)

    private fun state(menu: PauseMenu = menu()) = PauseMenuState(menu, TerminalStyle(), dark = true)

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
        val actions = PauseMenuActions({}, { picked += it }, {}, {}, {}, { null }, { emptyList() })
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
}
