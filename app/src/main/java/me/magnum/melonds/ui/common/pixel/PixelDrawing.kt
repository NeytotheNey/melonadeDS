package me.magnum.melonds.ui.common.pixel

import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.pointerInput

/** Takes every touch this layer's items don't, so nothing reaches what is under it. */
internal fun Modifier.blockTouchesBehind(): Modifier = pointerInput(Unit) {
    awaitPointerEventScope {
        while (true) {
            awaitPointerEvent()
        }
    }
}
