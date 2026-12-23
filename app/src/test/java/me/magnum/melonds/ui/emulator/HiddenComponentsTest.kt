package me.magnum.melonds.ui.emulator

import me.magnum.melonds.domain.model.Input
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.ui.emulator.model.ConnectedControllersState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class HiddenComponentsTest {

    private val controller = ConnectedControllersState.ControllersConnected(Input.entries.toList())
    private val none = ConnectedControllersState.NoControllers

    private fun hidesButtons(behaviour: SoftInputBehaviour?, controllers: ConnectedControllersState, isVisible: Boolean = true) =
        hidesGbaGameButtons(getHiddenComponents(behaviour, controllers, isVisible))

    @Test
    fun thePlayersSettingDecidesWhetherTheGameButtonsHide() {
        assertFalse(hidesButtons(SoftInputBehaviour.ALWAYS_VISIBLE, controller))
        assertTrue(hidesButtons(SoftInputBehaviour.ALWAYS_INVISIBLE, none))
        for (behaviour in listOf(null, SoftInputBehaviour.HIDE_SYSTEM_BUTTONS_WHEN_CONTROLLERS_CONNECTED, SoftInputBehaviour.HIDE_ALL_BUTTONS_ASSIGNED_TO_CONNECTED_CONTROLLERS)) {
            assertTrue(hidesButtons(behaviour, controller))
            assertFalse(hidesButtons(behaviour, none))
        }
        assertFalse(hidesButtons(SoftInputBehaviour.HIDE_ALL_BUTTONS_ASSIGNED_TO_CONNECTED_CONTROLLERS, ConnectedControllersState.ControllersConnected(listOf(Input.A))))
    }

    @Test
    fun switchedOffButtonsLeaveOnlyTheirSwitch() {
        assertTrue(hidesButtons(SoftInputBehaviour.ALWAYS_VISIBLE, none, isVisible = false))
        assertEquals(
            LayoutComponent.entries - LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT,
            getHiddenComponents(SoftInputBehaviour.ALWAYS_VISIBLE, none, isSoftInputVisible = false),
        )
    }
}
