package me.magnum.melonds.impl.layout

import android.content.Context
import android.hardware.display.DisplayManager
import android.view.Display
import androidx.core.content.getSystemService
import dagger.hilt.android.qualifiers.ApplicationContext
import me.magnum.melonds.extensions.DisplayMode
import me.magnum.melonds.extensions.findGbaPanelMode
import me.magnum.melonds.extensions.getPanelModes
import javax.inject.Inject

/** The two built-in panels of a dual-screen handheld: the top one is display 0. */
class BuiltInPanels @Inject constructor(
    @ApplicationContext private val context: Context,
    private val deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
) {

    /** The bottom panel's display, or null when the device does not have two built-in panels. */
    fun getBottomPanelId(): Int? {
        val displayManager = context.getSystemService<DisplayManager>() ?: return null
        val topPanel = displayManager.getDisplay(Display.DEFAULT_DISPLAY) ?: return null
        return displayManager.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION).firstOrNull {
            it.displayId != Display.DEFAULT_DISPLAY && !secondaryDisplaySelector.isCoverScreen(it.displayId) && deviceLayoutDisplayMapper.areBuiltInPanels(topPanel, it)
        }?.displayId
    }

    /** The mode that a GBA session's window on the panel [display] asks for, or null for none; a panel that is off still counts. */
    internal fun findGbaMode(display: Display): DisplayMode? {
        val otherPanel = GbaScreenPlacement.otherPanelId(display.displayId, getBottomPanelId())?.let { context.getSystemService<DisplayManager>()?.getDisplay(it) }
        return findGbaPanelMode(display.getPanelModes(), otherPanel?.getPanelModes())
    }

    /** Whether the panel [displayId] is on; each panel can sleep on its own. */
    fun isOn(displayId: Int): Boolean {
        return context.getSystemService<DisplayManager>()?.getDisplay(displayId)?.state == Display.STATE_ON
    }
}
