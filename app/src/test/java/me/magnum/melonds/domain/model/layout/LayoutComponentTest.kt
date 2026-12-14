package me.magnum.melonds.domain.model.layout

import me.magnum.melonds.domain.model.layout.LayoutComponent.BOTTOM_SCREEN
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTONS
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTONS_AB
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_HINGE
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_L
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_MICROPHONE_TOGGLE
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_PAUSE
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_QUICK_LOAD
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_QUICK_SAVE
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_R
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_RESET
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_REWIND
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_SELECT
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_START
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_SWAP_SCREENS
import me.magnum.melonds.domain.model.layout.LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT
import me.magnum.melonds.domain.model.layout.LayoutComponent.DPAD
import me.magnum.melonds.domain.model.layout.LayoutComponent.TOP_SCREEN
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Test

class LayoutComponentTest {

    private fun usedBy(system: RomSystem) = LayoutComponent.entries.filter { it.isUsedBy(system) }.toSet()

    private val utilityButtons = setOf(BUTTON_FAST_FORWARD_TOGGLE, BUTTON_TOGGLE_SOFT_INPUT, BUTTON_PAUSE, BUTTON_RESET, BUTTON_QUICK_SAVE, BUTTON_QUICK_LOAD, BUTTON_REWIND)

    @Test
    fun aGbaLayoutHasOneScreenTheGbaButtonsAndTheUtilityButtons() {
        val expected = setOf(TOP_SCREEN, DPAD, BUTTONS_AB, BUTTON_L, BUTTON_R, BUTTON_START, BUTTON_SELECT) + utilityButtons
        assertEquals(expected, usedBy(RomSystem.GBA))
    }

    @Test
    fun aDsLayoutHasEverythingButTheGbaPair() {
        val expected = setOf(TOP_SCREEN, BOTTOM_SCREEN, DPAD, BUTTONS, BUTTON_L, BUTTON_R, BUTTON_START, BUTTON_SELECT, BUTTON_HINGE, BUTTON_SWAP_SCREENS, BUTTON_MICROPHONE_TOGGLE) + utilityButtons
        assertEquals(expected, usedBy(RomSystem.DS))
    }
}
