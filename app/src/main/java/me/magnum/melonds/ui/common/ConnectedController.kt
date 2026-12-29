package me.magnum.melonds.ui.common

import android.content.Context
import android.hardware.input.InputManager
import android.view.InputDevice
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.core.content.getSystemService
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.conflate
import me.magnum.melonds.extensions.hasConfirmButton
import me.magnum.melonds.extensions.isController

/** Whether a controller with an A button is connected or built in, which the hints for one all start from. */
fun isControllerConnected(): Boolean {
    return InputDevice.getDeviceIds().any { id -> InputDevice.getDevice(id)?.let { it.isController() && it.hasConfirmButton() } == true }
}

/** Tells [isControllerConnected] now and as controllers come and go; to be collected on a thread with a looper. */
fun Context.observeControllerConnected(): Flow<Boolean> = callbackFlow {
    val inputManager = getSystemService<InputManager>()
    val listener = object : InputManager.InputDeviceListener {
        override fun onInputDeviceAdded(deviceId: Int) = update()
        override fun onInputDeviceRemoved(deviceId: Int) = update()
        override fun onInputDeviceChanged(deviceId: Int) = update()

        fun update() {
            // Fails only once nobody collects
            trySend(isControllerConnected())
        }
    }
    inputManager?.registerInputDeviceListener(listener, null)
    listener.update()
    awaitClose { inputManager?.unregisterInputDeviceListener(listener) }
}.conflate()

@Composable
fun rememberIsControllerConnected(): Boolean {
    if (LocalInspectionMode.current) return false

    val context = LocalContext.current
    // The current state comes first, so the first frame is already right
    val isConnected by remember(context) { context.observeControllerConnected() }.collectAsState(remember { isControllerConnected() })
    return isConnected
}
