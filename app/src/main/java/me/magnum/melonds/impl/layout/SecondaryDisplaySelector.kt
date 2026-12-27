package me.magnum.melonds.impl.layout

import android.content.Context
import android.hardware.display.DisplayManager
import android.view.Display
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import javax.inject.Inject
import javax.inject.Singleton

@Singleton
class SecondaryDisplaySelector @Inject constructor() {

    private companion object {
        val ExcludedDisplays = listOf(
            "HiddenDisplay", // Seems like a placeholder display present in some devices
            "WebRTC_ScreenCapture", // Used by apps that record the screen (e.g.: Discord)
        )
    }

    // Set on the main thread by CoverMascotSession; the displays from before its request, until the cover screen's ID is known
    @Volatile
    private var displayIdsBeforeCoverScreen: Set<Int>? = null
    // Kept after the session, as the cover screen goes away a moment later than the session does
    @Volatile
    private var coverScreenId: Int? = null

    /** Call before asking for the cover screen: until [onCoverScreenFound] or [onCoverScreenReleased], a new display counts as the cover screen. */
    fun onCoverScreenRequested(context: Context) {
        displayIdsBeforeCoverScreen = context.getSystemService<DisplayManager>()?.displays?.map { it.displayId }?.toSet()
    }

    fun onCoverScreenFound(displayId: Int) {
        coverScreenId = displayId
        displayIdsBeforeCoverScreen = null
    }

    fun onCoverScreenReleased() {
        displayIdsBeforeCoverScreen = null
    }

    /** Whether [displayId] is a foldable's cover screen, which the mascot has to itself. */
    fun isCoverScreen(displayId: Int): Boolean {
        return displayId == coverScreenId || displayIdsBeforeCoverScreen?.contains(displayId) == false
    }

    fun getSecondaryDisplay(context: Context): Display? {
        return findPresentationDisplay(context, ContextCompat.getDisplayOrDefault(context).displayId)
    }

    /** The presentation display other than display 0, which a GBA game from our UI leaves free; null on a device with one screen. */
    fun getSecondScreen(context: Context): Display? {
        return findPresentationDisplay(context, Display.DEFAULT_DISPLAY)
    }

    private fun findPresentationDisplay(context: Context, excludedDisplayId: Int): Display? {
        return context.getSystemService<DisplayManager>()?.let { displayManager ->
            displayManager.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION).firstOrNull {
                it.displayId != excludedDisplayId && it.name !in ExcludedDisplays && !isCoverScreen(it.displayId)
            }
        }
    }
}