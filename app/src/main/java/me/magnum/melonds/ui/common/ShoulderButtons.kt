package me.magnum.melonds.ui.common

import android.hardware.input.InputManager
import android.view.InputDevice
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.core.content.getSystemService
import me.magnum.melonds.extensions.hasShoulderButtons
import me.magnum.melonds.extensions.isController

/** Whether a controller with L and R is connected, kept up to date as controllers come and go. */
@Composable
fun rememberHasShoulderButtons(): Boolean {
    if (LocalInspectionMode.current) return false

    val context = LocalContext.current
    var hasShoulderButtons by remember { mutableStateOf(isShoulderControllerConnected()) }
    DisposableEffect(context) {
        val inputManager = context.getSystemService<InputManager>()
        val listener = object : InputManager.InputDeviceListener {
            override fun onInputDeviceAdded(deviceId: Int) = update()
            override fun onInputDeviceRemoved(deviceId: Int) = update()
            override fun onInputDeviceChanged(deviceId: Int) = update()

            private fun update() {
                hasShoulderButtons = isShoulderControllerConnected()
            }
        }
        inputManager?.registerInputDeviceListener(listener, null)
        // A controller may have come or gone since the first composition
        hasShoulderButtons = isShoulderControllerConnected()
        onDispose { inputManager?.unregisterInputDeviceListener(listener) }
    }
    return hasShoulderButtons
}

private fun isShoulderControllerConnected(): Boolean {
    return InputDevice.getDeviceIds().any { id -> InputDevice.getDevice(id)?.let { it.isController() && it.hasShoulderButtons() } == true }
}
