package me.magnum.melonds.ui.common

import android.os.Bundle
import android.view.WindowManager
import androidx.appcompat.app.AppCompatActivity
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.domain.repositories.SettingsRepository
import javax.inject.Inject

/** Shows the app name on the upper panel while the menus are on the lower one; DualScreenLayoutController runs it. */
@AndroidEntryPoint
class DualScreenNameActivity : AppCompatActivity() {

    @Inject
    lateinit var settingsRepository: SettingsRepository

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // A focusable window keeps focus after a tap and the keys stop reaching the menus; it stays touchable
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        setContentView(AppNameView(this, settingsRepository))
    }
}
