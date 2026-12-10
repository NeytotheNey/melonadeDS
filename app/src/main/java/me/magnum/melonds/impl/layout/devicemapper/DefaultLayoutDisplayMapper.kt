package me.magnum.melonds.impl.layout.devicemapper

import android.app.ActivityOptions
import android.content.Context
import android.hardware.display.DeviceProductInfo
import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Bundle
import android.view.Display
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.impl.layout.DeviceLayoutDisplayMapper

class DefaultLayoutDisplayMapper(context: Context) : DeviceLayoutDisplayMapper(context) {

    override fun mapDisplaysToLayoutDisplays(currentDisplay: Display, secondaryDisplay: Display?): LayoutDisplayPair {
        val mainLayoutDisplay = mapDisplayToLayoutDisplay(
            display = currentDisplay,
            displayType = if (currentDisplay.isBuiltInPanel()) LayoutDisplay.Type.BUILT_IN else LayoutDisplay.Type.EXTERNAL,
        )
        val secondaryLayoutDisplay = secondaryDisplay?.let {
            mapDisplayToLayoutDisplay(
                display = it,
                displayType = if (it.isBuiltInPanel()) LayoutDisplay.Type.BUILT_IN else LayoutDisplay.Type.EXTERNAL,
            )
        }

        return LayoutDisplayPair(mainLayoutDisplay, secondaryLayoutDisplay)
    }
}

/** Whether the display is a built-in panel, such as either screen of a dual-screen handheld, not an external monitor. */
internal fun Display.isBuiltInPanel(): Boolean {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        when (deviceProductInfo?.connectionToSinkType) {
            DeviceProductInfo.CONNECTION_TO_SINK_BUILT_IN -> return true
            DeviceProductInfo.CONNECTION_TO_SINK_DIRECT, DeviceProductInfo.CONNECTION_TO_SINK_TRANSITIVE -> return false
            DeviceProductInfo.CONNECTION_TO_SINK_UNKNOWN, null -> Unit
        }
    }
    return flags and Display.FLAG_PRIVATE == 0 && (name == "Built-in Screen" || name == "Built-in Screen#2")
}

/** Launch options that start an activity on display 0 when on another built-in panel, or null to use the caller's display. */
fun defaultDisplayLaunchOptions(context: Context, deviceLayoutDisplayMapper: DeviceLayoutDisplayMapper): Bundle? {
    val currentDisplay = ContextCompat.getDisplayOrDefault(context)
    if (currentDisplay.displayId == Display.DEFAULT_DISPLAY) {
        return null
    }
    val defaultDisplay = context.getSystemService<DisplayManager>()?.getDisplay(Display.DEFAULT_DISPLAY) ?: return null
    if (!deviceLayoutDisplayMapper.areBuiltInPanels(defaultDisplay, currentDisplay)) {
        return null
    }
    return ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle()
}
