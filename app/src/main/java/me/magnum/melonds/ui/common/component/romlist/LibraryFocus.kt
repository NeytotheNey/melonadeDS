package me.magnum.melonds.ui.common.component.romlist

import android.net.Uri
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import me.magnum.melonds.domain.model.rom.Rom

val LocalLibraryFocus = staticCompositionLocalOf<LibraryFocus?> { null }

/** Where the library screen's focus is, and where it goes when it has to go somewhere on purpose. */
@Stable
class LibraryFocus {
    /** The ROM whose tile takes the focus back, for example now that the details it opened have closed. */
    var pendingRomUri by mutableStateOf<Uri?>(null)

    /** On the open view's tab, the way back up to the controls from the first row of tiles. */
    val controlsFocusRequester = FocusRequester()

    /** The ROM whose tile had the focus last, or null when one of the controls above the tiles had it. */
    var lastRomUri: Uri? = null
        private set
    private var lastControl = controlsFocusRequester

    fun onRomFocused(romUri: Uri) {
        lastRomUri = romUri
    }

    fun onControlFocused(control: FocusRequester) {
        lastRomUri = null
        lastControl = control
    }

    /** Gives the focus back to what had it before a panel or the details took it. */
    fun restore() {
        val romUri = lastRomUri
        if (romUri != null) {
            pendingRomUri = romUri
        } else if (!lastControl.requestFocus()) {
            controlsFocusRequester.requestFocus()
        }
    }
}

/** Lets a control above the tiles take the focus through [requester], and get it back from [LibraryFocus.restore]. */
@Composable
internal fun Modifier.libraryControlFocus(requester: FocusRequester): Modifier {
    val libraryFocus = LocalLibraryFocus.current
    return focusRequester(requester).onFocusChanged {
        if (it.isFocused) libraryFocus?.onControlFocused(requester)
    }
}

/** Tells [LocalLibraryFocus] when the focus is on this ROM's tile or on one of its buttons. */
@Composable
internal fun Modifier.reportsRomFocus(rom: Rom): Modifier {
    val libraryFocus = LocalLibraryFocus.current
    return onFocusChanged {
        if (it.hasFocus) libraryFocus?.onRomFocused(rom.uri)
    }
}

/** The requester for a ROM's tile, which asks for focus when [LocalLibraryFocus] names this ROM. */
@Composable
internal fun rememberReturningFocusRequester(rom: Rom): FocusRequester {
    val focusRequester = remember { FocusRequester() }
    val libraryFocus = LocalLibraryFocus.current
    if (libraryFocus?.pendingRomUri == rom.uri) {
        LaunchedEffect(Unit) {
            if (focusRequester.requestFocus()) {
                libraryFocus.pendingRomUri = null
            }
        }
    }
    return focusRequester
}
