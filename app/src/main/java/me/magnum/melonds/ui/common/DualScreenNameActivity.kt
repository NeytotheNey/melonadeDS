package me.magnum.melonds.ui.common

import android.os.Bundle
import android.view.WindowManager
import androidx.appcompat.app.AppCompatActivity

/**
 * Shows the app name on the upper panel (display 0) of a dual-screen device while the menus are on the lower panel. DualScreenLayoutController
 * starts and finishes it, and gives the focus back to the menus when it resumes.
 */
class DualScreenNameActivity : AppCompatActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // A focusable window keeps the focus after a tap, and the keys then no longer reach the menus. The window stays touchable, so a tap
        // lands here and not on the launcher below
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        setContentView(createAppNameView(this))
    }
}
