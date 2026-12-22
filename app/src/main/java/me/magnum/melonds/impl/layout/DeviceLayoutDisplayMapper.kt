package me.magnum.melonds.impl.layout

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Point
import android.os.Build
import android.view.Display
import android.view.WindowManager
import androidx.core.content.getSystemService
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair

abstract class DeviceLayoutDisplayMapper(private val context: Context) {

    abstract fun mapDisplaysToLayoutDisplays(currentDisplay: Display, secondaryDisplay: Display?): LayoutDisplayPair

    /** Whether this device sees both displays as built-in panels, such as a dual-screen handheld. */
    fun areBuiltInPanels(upperPanel: Display, lowerPanel: Display): Boolean {
        val displays = mapDisplaysToLayoutDisplays(upperPanel, lowerPanel)
        return displays.mainScreenDisplay.type == LayoutDisplay.Type.BUILT_IN && displays.secondaryScreenDisplay?.type == LayoutDisplay.Type.BUILT_IN
    }

    protected fun mapDisplayToLayoutDisplay(display: Display, displayType: LayoutDisplay.Type): LayoutDisplay {
        // WindowMetrics API is available since API 30 (Android R), but there seems to be some issues regarding window context creation on that API version
        val (width, height) = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val typePresentation = 2037 // WindowManager.LayoutParams.TYPE_PRESENTATION, a valid window type that the SDK hides, so lint rejects it
            val displayContextType = if ((display.flags and Display.FLAG_PRIVATE) != 0) WindowManager.LayoutParams.TYPE_PRIVATE_PRESENTATION else typePresentation
            @SuppressLint("WrongConstant")
            val displayWindowContext = context.createDisplayContext(display).createWindowContext(displayContextType, null)
            val displayWindowManager = displayWindowContext.getSystemService<WindowManager>()!!

            val rect = displayWindowManager.currentWindowMetrics.bounds
            rect.width() to rect.height()
        } else {
            val point = Point()
            display.getRealSize(point)
            point.x to point.y
        }

        return LayoutDisplay(
            id = display.displayId,
            type = displayType,
            width = width,
            height = height,
        )
    }
}