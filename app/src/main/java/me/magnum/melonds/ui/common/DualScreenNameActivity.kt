package me.magnum.melonds.ui.common

import android.os.Bundle
import android.view.WindowManager
import androidx.appcompat.app.AppCompatActivity

/** Shows the app name on the upper panel while the menus are on the lower one; DualScreenLayoutController runs it. */
class DualScreenNameActivity : AppCompatActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // A focusable window keeps focus after a tap and the keys stop reaching the menus; it stays touchable
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        setContentView(createAppNameView(this))
    }
}
