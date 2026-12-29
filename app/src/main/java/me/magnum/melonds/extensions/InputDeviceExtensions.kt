package me.magnum.melonds.extensions

import android.view.InputDevice
import android.view.KeyEvent

/** Whether this is a real gamepad or joystick, built in or connected. */
fun InputDevice.isController(): Boolean {
    return isEnabled && !isVirtual && (supportsSource(InputDevice.SOURCE_GAMEPAD) || supportsSource(InputDevice.SOURCE_JOYSTICK))
}

fun InputDevice.hasConfirmButton(): Boolean = hasKeys(KeyEvent.KEYCODE_BUTTON_A).all { it }
