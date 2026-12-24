package me.magnum.melonds.extensions

import android.view.Window
import android.view.WindowManager
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat

inline val Window.insetsControllerCompat: WindowInsetsControllerCompat?
    get() = WindowCompat.getInsetsController(this, decorView)

/** Hides or shows the status bar and nothing else; while hidden, a swipe from the top edge brings it for a moment. */
fun Window.setStatusBarHidden(isHidden: Boolean) {
    insetsControllerCompat?.let {
        if (isHidden) {
            it.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            it.hide(WindowInsetsCompat.Type.statusBars())
        } else {
            it.show(WindowInsetsCompat.Type.statusBars())
        }
    }
}

/** Hides the navigation bar and, unless [showStatusBar], the status bar, keeping the window size. */
@Suppress("DEPRECATION")
fun Window.setupGameSystemBars(showStatusBar: Boolean) {
    // This runs on every focus change and each switch relayouts the window, so only switch when the flag doesn't match.
    val isFullscreen = (attributes.flags and WindowManager.LayoutParams.FLAG_FULLSCREEN) != 0
    if (showStatusBar && isFullscreen) {
        clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN)
        WindowCompat.setDecorFitsSystemWindows(this, false)
        attributes = attributes.apply { layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER }
    } else if (!showStatusBar && !isFullscreen) {
        addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN)
        WindowCompat.setDecorFitsSystemWindows(this, true)
        attributes = attributes.apply { layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_DEFAULT }
    }

    insetsControllerCompat?.let {
        if (showStatusBar) {
            it.show(WindowInsetsCompat.Type.statusBars())
        } else {
            it.hide(WindowInsetsCompat.Type.statusBars())
        }
        it.hide(WindowInsetsCompat.Type.navigationBars())
        it.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    }
}
