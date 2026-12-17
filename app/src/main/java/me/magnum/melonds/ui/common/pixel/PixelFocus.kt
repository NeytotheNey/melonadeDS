package me.magnum.melonds.ui.common.pixel

import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalWindowInfo

/** Shows a Compose focus as a tile's ring; put [modifier] before the clickable whose focus it reports. */
@Stable
class PixelFocus {
    private var isFocused by mutableStateOf(false)

    val modifier = Modifier.onFocusChanged { isFocused = it.isFocused }

    /** Compose keeps its focus when the window is covered or touch takes over, where a ring would mark something no D-pad is on. */
    val showsRing: Boolean
        @Composable get() = isFocused && LocalWindowInfo.current.isWindowFocused && LocalInputModeManager.current.inputMode == InputMode.Keyboard
}

@Composable
fun rememberPixelFocus(): PixelFocus = remember { PixelFocus() }

/** A requester whose target takes the focus as soon as keys are in use: at once, or at the first key press after a touch. */
@Composable
fun rememberKeyFocusRequester(): FocusRequester {
    val requester = remember { FocusRequester() }
    val inputMode = LocalInputModeManager.current.inputMode
    LaunchedEffect(inputMode) {
        if (inputMode == InputMode.Keyboard) {
            requester.requestFocus()
        }
    }
    return requester
}
