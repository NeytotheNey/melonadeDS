package me.magnum.melonds.impl.layout

import android.content.Context
import android.hardware.display.DisplayManager
import android.view.Display
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import javax.inject.Inject

class SecondaryDisplaySelector @Inject constructor() {

    private companion object {
        val ExcludedDisplays = listOf(
            "HiddenDisplay", // Seems like a placeholder display present in some devices
            "WebRTC_ScreenCapture", // Used by apps that record the screen (e.g.: Discord)
        )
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
                it.displayId != excludedDisplayId && it.name !in ExcludedDisplays
            }
        }
    }
}