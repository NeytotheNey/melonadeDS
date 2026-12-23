package me.magnum.melonds.ui.emulator

import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.ui.emulator.model.ConnectedControllersState

/** The components that [softInputBehaviour] hides with these [controllers], and nearly all of them while the player switched them off. */
internal fun getHiddenComponents(softInputBehaviour: SoftInputBehaviour?, controllers: ConnectedControllersState, isSoftInputVisible: Boolean): List<LayoutComponent> {
    var hiddenComponents = when(softInputBehaviour) {
        SoftInputBehaviour.ALWAYS_VISIBLE -> emptyList()
        SoftInputBehaviour.HIDE_SYSTEM_BUTTONS_WHEN_CONTROLLERS_CONNECTED, null -> {
            when(controllers) {
                ConnectedControllersState.NoControllers -> emptyList()
                is ConnectedControllersState.ControllersConnected -> listOf(
                    LayoutComponent.BUTTONS,
                    LayoutComponent.BUTTONS_AB,
                    LayoutComponent.DPAD,
                    LayoutComponent.BUTTON_L,
                    LayoutComponent.BUTTON_R,
                    LayoutComponent.BUTTON_START,
                    LayoutComponent.BUTTON_SELECT
                )
            }
        }
        SoftInputBehaviour.HIDE_ALL_BUTTONS_ASSIGNED_TO_CONNECTED_CONTROLLERS -> when(controllers) {
            ConnectedControllersState.NoControllers -> emptyList()
            is ConnectedControllersState.ControllersConnected -> {
                LayoutComponent.entries.filter {
                    // The component can be hidden if all matching inputs are assigned to connected controllers
                    it.matchingInputs.all {
                        controllers.assignedInputs.contains(it)
                    }
                }
            }
        }
        SoftInputBehaviour.ALWAYS_INVISIBLE -> LayoutComponent.entries.toList()
    }

    if (!isSoftInputVisible) {
        // Hide everything except the soft input toggle button if it was not already hidden by the soft input behaviour logic
        hiddenComponents = if (hiddenComponents.contains(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT)) {
            LayoutComponent.entries.toList()
        } else {
            LayoutComponent.entries.toList().filter { it != LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT}
        }
    }

    return hiddenComponents
}

/** Whether none of a GBA game's buttons is left, which gives their room to the picture. */
internal fun hidesGbaGameButtons(hiddenComponents: List<LayoutComponent>): Boolean = hiddenComponents.containsAll(GBA_GAME_BUTTONS)

private val GBA_GAME_BUTTONS = listOf(
    LayoutComponent.DPAD,
    LayoutComponent.BUTTONS_AB,
    LayoutComponent.BUTTON_L,
    LayoutComponent.BUTTON_R,
    LayoutComponent.BUTTON_START,
    LayoutComponent.BUTTON_SELECT,
)
