package me.magnum.melonds.ui.settings

import android.graphics.Color
import android.os.Bundle
import android.util.TypedValue
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import androidx.activity.SystemBarStyle
import androidx.activity.enableEdgeToEdge
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.toArgb
import androidx.core.graphics.drawable.toDrawable
import androidx.core.view.ViewCompat
import androidx.core.view.doOnAttach
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import androidx.core.view.updatePadding
import androidx.fragment.app.Fragment
import androidx.fragment.app.FragmentManager
import androidx.fragment.app.commit
import androidx.fragment.app.commitNow
import androidx.lifecycle.lifecycleScope
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.databinding.ActivitySettingsBinding
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.pixel.PixelPalette
import me.magnum.melonds.ui.common.pixel.PixelPalettes
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.settings.fragments.BasePreferenceFragment
import me.magnum.melonds.ui.settings.fragments.CustomFirmwarePreferencesFragment
import me.magnum.melonds.ui.settings.fragments.MainPreferencesFragment
import javax.inject.Inject

@AndroidEntryPoint
class SettingsActivity : AppCompatActivity(), PreferenceFragmentCompat.OnPreferenceStartFragmentCallback {

    companion object {
        const val KEY_ENTRY_POINT = "entry_point"

        const val CUSTOM_FIRMWARE_ENTRY_POINT = "custom_firmware_entry_point"
    }

    @Inject
    lateinit var settingsRepository: SettingsRepository

    private lateinit var binding: ActivitySettingsBinding

    /** The menu colors Settings is drawn in; they follow a change on the Menu colors page at once. */
    var palette by mutableStateOf(PixelPalettes.CLASSIC)
        private set

    private var headerTitle by mutableStateOf("")
    private var headerSubtitle by mutableStateOf<String?>(null)

    // Asks for the palette each time, since the system bars are also set up again on some configuration changes
    private val barStyle = SystemBarStyle.auto(Color.TRANSPARENT, Color.TRANSPARENT) { !palette.isLight }

    private val touchModeListener = ViewTreeObserver.OnTouchModeChangeListener { updateHints() }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Before the content, so its first frame has the player's colors
        applyPalette(settingsRepository.getPixelPalette().toPixelPalette(this))
        binding = ActivitySettingsBinding.inflate(layoutInflater)
        setContentView(binding.root)

        binding.settingsHeader.setContent {
            PixelTheme(palette) {
                SettingsHeader(headerTitle, headerSubtitle, onBack = { onBackPressedDispatcher.onBackPressed() })
            }
        }
        binding.settingsHints.setContent {
            PixelTheme(palette) {
                SettingsHints()
            }
        }

        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets ->
            val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            binding.settingsHeader.updatePadding(left = insets.left, top = insets.top, right = insets.right)
            binding.settingsHints.updatePadding(left = insets.left, right = insets.right, bottom = insets.bottom)
            binding.settingsContainer.updateLayoutParams<ViewGroup.MarginLayoutParams> {
                leftMargin = insets.left
                rightMargin = insets.right
            }

            // The pages take the bottom inset, unless the hints are under them
            val bottom = if (binding.settingsHints.isVisible) insets.bottom else 0
            windowInsets.inset(insets.left, insets.top, insets.right, bottom)
        }
        binding.root.viewTreeObserver.addOnTouchModeChangeListener(touchModeListener)
        // The window's touch mode is only known once the views are attached to it
        binding.root.doOnAttach { updateHints() }

        supportFragmentManager.registerFragmentLifecycleCallbacks(PageBackgrounds(), false)
        supportFragmentManager.addOnBackStackChangedListener {
            updateTitle()
        }

        if (savedInstanceState == null) {
            val entryPoint = when (intent.extras?.getString(KEY_ENTRY_POINT)) {
                CUSTOM_FIRMWARE_ENTRY_POINT -> CustomFirmwarePreferencesFragment::class
                else -> MainPreferencesFragment::class
            }

            supportFragmentManager.commitNow {
                replace(binding.settingsContainer.id, entryPoint.java, null)
            }
        }
        updateTitle()

        lifecycleScope.launch {
            settingsRepository.observePixelPalette().distinctUntilChanged().collect {
                applyPalette(it.toPixelPalette(this@SettingsActivity))
                supportFragmentManager.fragments.forEach { fragment -> (fragment as? BasePreferenceFragment)?.refreshRows() }
            }
        }
    }

    override fun onDestroy() {
        binding.root.viewTreeObserver.removeOnTouchModeChangeListener(touchModeListener)
        super.onDestroy()
    }

    /** Takes [newPalette], with system bar icons that can be seen on it. */
    private fun applyPalette(newPalette: PixelPalette) {
        palette = newPalette
        enableEdgeToEdge(barStyle, barStyle)
        window.setBackgroundDrawable(newPalette.background.toArgb().toDrawable())
    }

    // The hints show only while keys are in use, and take the bottom inset from the pages while they show
    private fun updateHints() {
        val showsHints = !binding.root.isInTouchMode
        if (binding.settingsHints.isVisible != showsHints) {
            binding.settingsHints.isVisible = showsHints
            ViewCompat.requestApplyInsets(binding.root)
        }
    }

    private fun updateTitle() {
        val fragment = supportFragmentManager.findFragmentById(binding.settingsContainer.id)
        headerTitle = (fragment as? PreferenceFragmentTitleProvider)?.getTitle() ?: return
        headerSubtitle = if (fragment is MainPreferencesFragment) null else getString(R.string.settings)
    }

    override fun onPreferenceStartFragment(caller: PreferenceFragmentCompat, pref: Preference): Boolean {
        val fragmentClassName = pref.fragment ?: return false

        val fragment = supportFragmentManager.fragmentFactory.instantiate(ClassLoader.getSystemClassLoader(), fragmentClassName).apply {
            arguments = pref.extras
        }

        showPage(fragment)
        return true
    }

    /** Opens [fragment] as a new settings page on top of the current one; Back returns. */
    fun showPage(fragment: Fragment) {
        supportFragmentManager.commit {
            setCustomAnimations(R.anim.fragment_translate_enter_push, R.anim.fragment_translate_exit_push, R.anim.fragment_translate_enter_pop, R.anim.fragment_translate_exit_pop)
            replace(binding.settingsContainer.id, fragment)
            addToBackStack(null)
        }
    }

    // The Compose pages keep their Material look, so they get the Material surface behind them rather than the menu colors
    private inner class PageBackgrounds : FragmentManager.FragmentLifecycleCallbacks() {
        override fun onFragmentViewCreated(fm: FragmentManager, f: Fragment, v: View, savedInstanceState: Bundle?) {
            if (f !is PreferenceFragmentCompat) {
                val surface = TypedValue()
                theme.resolveAttribute(com.google.android.material.R.attr.colorSurface, surface, true)
                v.setBackgroundColor(surface.data)
            }
        }
    }
}
