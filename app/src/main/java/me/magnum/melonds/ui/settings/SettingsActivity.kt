package me.magnum.melonds.ui.settings

import android.graphics.Color
import android.os.Bundle
import android.util.TypedValue
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import androidx.activity.OnBackPressedCallback
import androidx.activity.SystemBarStyle
import androidx.activity.enableEdgeToEdge
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.toArgb
import androidx.core.graphics.drawable.toDrawable
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.doOnAttach
import androidx.core.view.doOnLayout
import androidx.core.view.isInvisible
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import androidx.core.view.updatePadding
import androidx.fragment.app.Fragment
import androidx.fragment.app.FragmentManager
import androidx.fragment.app.commit
import androidx.fragment.app.commitNow
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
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
import me.magnum.melonds.ui.common.pixel.dividerColor
import me.magnum.melonds.ui.common.pixel.toPixelPalette
import me.magnum.melonds.ui.settings.fragments.BasePreferenceFragment
import me.magnum.melonds.ui.settings.fragments.CustomFirmwarePreferencesFragment
import me.magnum.melonds.ui.settings.fragments.MainPreferencesFragment
import me.magnum.melonds.ui.settings.fragments.VideoPreferencesFragment
import me.magnum.melonds.ui.settings.rows.ValuePanelAdapter
import me.magnum.melonds.ui.settings.rows.afterRowsLaidOut
import me.magnum.melonds.ui.settings.rows.cellPx
import javax.inject.Inject

/**
 * The settings pages under a pixel header. A wide window shows two sides: the main page on the left and the open
 * page on the right, where the pages it opens stack. A narrow window shows the main page or the open page.
 */
@AndroidEntryPoint
class SettingsActivity : AppCompatActivity(), PreferenceFragmentCompat.OnPreferenceStartFragmentCallback {

    companion object {
        const val KEY_ENTRY_POINT = "entry_point"

        const val CUSTOM_FIRMWARE_ENTRY_POINT = "custom_firmware_entry_point"

        // The Duo's lower screen, about 555dp wide, is the smallest that has room for both sides
        private const val TWO_SIDES_MIN_WIDTH_DP = 520

        private const val KEY_OPEN_PAGE = "open_page"
        private const val KEY_IS_ENTRY_PAGE = "is_entry_page"
        private const val KEY_VALUE_PANEL = "value_panel"

        // The space between the screen edges and the panel's rows, as on the pages
        private const val PANEL_MARGIN_CELLS = 8
    }

    @Inject
    lateinit var settingsRepository: SettingsRepository

    private lateinit var binding: ActivitySettingsBinding

    /** The menu colors Settings is drawn in; they follow a change on the Menu colors page at once. */
    var palette by mutableStateOf(PixelPalettes.CLASSIC)
        private set

    /** Whether the window is wide enough for the main page and the open page side by side. */
    var isTwoSides = false
        private set

    /** The class of the page opened from the main page, under any pages it opened itself. */
    var openPage: String? = null
        private set

    // The page the activity was started on, which Back on a narrow window leaves Settings from
    private var isEntryPage = false

    /** A list setting whose values the panel shows, and the page it is on. */
    private class ValuePanel(val preference: ListPreference, val page: BasePreferenceFragment)

    private var valuePanel: ValuePanel? = null

    // The list setting whose panel was open before a width change, while its page still loads its values.
    // Dropped when another panel opens or the page changes.
    private var pendingValuePanelKey: String? = null

    private var headerTitle by mutableStateOf("")
    private var headerSubtitle by mutableStateOf<String?>(null)
    private var hintSet by mutableStateOf(SettingsHintSet.PAGE)

    // Asks for the palette each time, since the system bars are also set up again on some configuration changes
    private val barStyle = SystemBarStyle.auto(Color.TRANSPARENT, Color.TRANSPARENT) { !palette.isLight }

    private val touchModeListener = ViewTreeObserver.OnTouchModeChangeListener { updateHints() }
    private val focusListener = ViewTreeObserver.OnGlobalFocusChangeListener { _, _ -> updateHintSet() }

    private val mainFragment get() = supportFragmentManager.findFragmentById(R.id.settings_main_container) as? MainPreferencesFragment
    private val pageFragment get() = supportFragmentManager.findFragmentById(R.id.settings_container)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        isTwoSides = resources.configuration.screenWidthDp >= TWO_SIDES_MIN_WIDTH_DP
        openPage = savedInstanceState?.getString(KEY_OPEN_PAGE)
        isEntryPage = savedInstanceState?.getBoolean(KEY_IS_ENTRY_PAGE) ?: false

        binding = ActivitySettingsBinding.inflate(layoutInflater)
        // Before the content, so its first frame has the player's colors
        applyPalette(settingsRepository.getPixelPalette().toPixelPalette(this))
        setContentView(binding.root)

        binding.settingsHeader.setContent {
            PixelTheme(palette) {
                SettingsHeader(headerTitle, headerSubtitle, onBack = { onBackPressedDispatcher.onBackPressed() })
            }
        }
        binding.settingsHints.setContent {
            PixelTheme(palette) {
                SettingsHints(hintSet)
            }
        }
        binding.settingsSideDivider.updateLayoutParams { width = binding.root.cellPx }

        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets ->
            val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
            binding.settingsHeader.updatePadding(left = insets.left, top = insets.top, right = insets.right)
            binding.settingsHints.updatePadding(left = insets.left, right = insets.right, bottom = insets.bottom)
            binding.settingsSides.updateLayoutParams<ViewGroup.MarginLayoutParams> {
                leftMargin = insets.left
                rightMargin = insets.right
            }

            // The pages take the bottom inset, unless the hints are under them
            val bottom = if (binding.settingsHints.isVisible) insets.bottom else 0
            val margin = PANEL_MARGIN_CELLS * binding.root.cellPx
            // The panel ends above the hints while they show, else at the screen's bottom edge
            binding.settingsValuePanel.updatePadding(left = insets.left + margin, right = insets.right + margin, bottom = insets.bottom - bottom + margin)
            windowInsets.inset(insets.left, insets.top, insets.right, bottom)
        }
        binding.root.viewTreeObserver.addOnTouchModeChangeListener(touchModeListener)
        binding.root.viewTreeObserver.addOnGlobalFocusChangeListener(focusListener)
        // The window's touch mode is only known once the views are attached to it
        binding.root.doOnAttach { updateHints() }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() = goBack()
        })
        supportFragmentManager.registerFragmentLifecycleCallbacks(PageBackgrounds(), false)
        supportFragmentManager.addOnBackStackChangedListener {
            pendingValuePanelKey = null
            updateTitle()
        }

        if (savedInstanceState == null) {
            supportFragmentManager.commitNow {
                replace(R.id.settings_main_container, MainPreferencesFragment::class.java, null)
            }
            if (intent.extras?.getString(KEY_ENTRY_POINT) == CUSTOM_FIRMWARE_ENTRY_POINT) {
                openRootPage(CustomFirmwarePreferencesFragment(), animate = false)
                isEntryPage = true
            }
        }
        if (isTwoSides && pageFragment == null) {
            openRootPage(VideoPreferencesFragment(), animate = false)
        }
        updateSides()
        updateTitle()
        if (savedInstanceState == null) {
            // Keys start on the main page, also when a page is open beside it, unless Settings was opened on a page.
            // Posted, as the pages only have views once the activity has started.
            binding.root.post {
                if (isEntryPage) focusPage(pageFragment) else mainFragment?.focusPageRow(openPage)
            }
        }

        // A list setting's panel stays open through a width change, also when its values load later
        savedInstanceState?.getString(KEY_VALUE_PANEL)?.let { key ->
            val page = pageFragment as? BasePreferenceFragment
            val preference = page?.findPreference<ListPreference>(key)
            if (preference != null && preference.isVisible) {
                if (preference.entries != null) openValuePanel(preference, page) else pendingValuePanelKey = key
            }
        }

        lifecycleScope.launch {
            settingsRepository.observePixelPalette().distinctUntilChanged().collect {
                applyPalette(it.toPixelPalette(this@SettingsActivity))
                refreshRows()
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(KEY_OPEN_PAGE, openPage)
        outState.putBoolean(KEY_IS_ENTRY_PAGE, isEntryPage)
        outState.putString(KEY_VALUE_PANEL, valuePanel?.preference?.key ?: pendingValuePanelKey)
    }

    override fun onDestroy() {
        binding.root.viewTreeObserver.removeOnTouchModeChangeListener(touchModeListener)
        binding.root.viewTreeObserver.removeOnGlobalFocusChangeListener(focusListener)
        super.onDestroy()
    }

    /** Takes [newPalette], with system bar icons that can be seen on it. */
    private fun applyPalette(newPalette: PixelPalette) {
        palette = newPalette
        enableEdgeToEdge(barStyle, barStyle)
        window.setBackgroundDrawable(newPalette.background.toArgb().toDrawable())
        binding.settingsSideDivider.setBackgroundColor(newPalette.dividerColor.toArgb())
    }

    private fun refreshRows() {
        supportFragmentManager.fragments.forEach { (it as? BasePreferenceFragment)?.refreshRows() }
    }

    // The hints show only while keys are in use, and take the bottom inset from the pages while they show
    private fun updateHints() {
        val showsHints = !binding.root.isInTouchMode
        if (binding.settingsHints.isVisible != showsHints) {
            binding.settingsHints.isVisible = showsHints
            ViewCompat.requestApplyInsets(binding.root)
        }
        updateHintSet()
    }

    private fun updateHintSet() {
        val focus = currentFocus
        hintSet = when {
            valuePanel != null -> SettingsHintSet.PANEL
            focus == null -> SettingsHintSet.PAGE
            !isOnMainSide(focus) -> if (focus.getTag(R.id.pixel_row_adjustable) == true) SettingsHintSet.PAGE_ADJUST else SettingsHintSet.PAGE
            isTwoSides -> SettingsHintSet.MAIN_SIDE
            else -> SettingsHintSet.MAIN
        }
    }

    // Two sides show both containers; one side shows the open page, or the main page while none is open
    private fun updateSides() {
        val hasPage = pageFragment != null
        binding.settingsMainContainer.isVisible = isTwoSides || !hasPage
        binding.settingsContainer.isVisible = hasPage
        binding.settingsSideDivider.isVisible = isTwoSides
    }

    private fun updateTitle() {
        val page = pageFragment as? PreferenceFragmentTitleProvider
        val settings = getString(R.string.settings)
        val panel = valuePanel
        when {
            panel != null -> {
                headerTitle = panel.preference.title?.toString().orEmpty()
                headerSubtitle = (panel.page as? PreferenceFragmentTitleProvider)?.getTitle()
            }
            isTwoSides -> {
                headerTitle = settings
                headerSubtitle = page?.getTitle()
            }
            page != null -> {
                headerTitle = page.getTitle()
                headerSubtitle = settings
            }
            else -> {
                headerTitle = settings
                headerSubtitle = null
            }
        }
    }

    override fun onPreferenceStartFragment(caller: PreferenceFragmentCompat, pref: Preference): Boolean {
        val fragmentClassName = pref.fragment ?: return false
        if (caller is MainPreferencesFragment && fragmentClassName == openPage) {
            // Back to the top of the page that is already open
            supportFragmentManager.popBackStackImmediate(null, FragmentManager.POP_BACK_STACK_INCLUSIVE)
            updateSides()
            updateTitle()
            focusPage(pageFragment)
            return true
        }

        val fragment = supportFragmentManager.fragmentFactory.instantiate(classLoader, fragmentClassName).apply {
            arguments = pref.extras
        }
        if (caller is MainPreferencesFragment) {
            openRootPage(fragment, animate = true)
            isEntryPage = false
            focusPage(fragment)
        } else {
            showPage(fragment)
        }
        return true
    }

    /** Opens [fragment] as a new settings page on top of the current one; Back returns. */
    fun showPage(fragment: Fragment) {
        supportFragmentManager.commit {
            setCustomAnimations(R.anim.fragment_translate_enter_push, R.anim.fragment_translate_exit_push, R.anim.fragment_translate_enter_pop, R.anim.fragment_translate_exit_pop)
            replace(R.id.settings_container, fragment)
            addToBackStack(null)
        }
        supportFragmentManager.executePendingTransactions()
        focusPage(fragment)
    }

    // A page of the main page replaces the open page and the pages it opened
    private fun openRootPage(fragment: Fragment, animate: Boolean) {
        pendingValuePanelKey = null
        supportFragmentManager.popBackStackImmediate(null, FragmentManager.POP_BACK_STACK_INCLUSIVE)
        supportFragmentManager.commitNow {
            if (animate) setCustomAnimations(R.anim.fragment_translate_enter_push, R.anim.fragment_translate_exit_push)
            replace(R.id.settings_container, fragment)
        }
        openPage = fragment.javaClass.name
        updateSides()
        updateTitle()
        mainFragment?.refreshRows()
    }

    // One side only: back from the open page to the main page
    private fun closeRootPage() {
        val page = pageFragment ?: return
        val closedPage = openPage
        pendingValuePanelKey = null
        supportFragmentManager.commitNow {
            remove(page)
        }
        openPage = null
        updateSides()
        updateTitle()
        mainFragment?.focusPageRow(closedPage)
    }

    /** Shows the values of [preference], on [page], in the panel over both sides, with the keys on the current value. */
    fun openValuePanel(preference: ListPreference, page: BasePreferenceFragment) {
        val entries = preference.entries ?: return
        val checked = preference.findIndexOfValue(preference.value)
        pendingValuePanelKey = null
        valuePanel = ValuePanel(preference, page)
        val list = binding.settingsValuePanel
        list.adapter = ValuePanelAdapter(entries, checked, palette, ::pickValue)
        list.isVisible = true
        // Nothing under the panel takes the focus or a touch
        binding.settingsSides.isInvisible = true
        updateTitle()
        updateHintSet()
        val position = checked.coerceAtLeast(0)
        list.scrollToPosition(position)
        list.afterRowsLaidOut { list.findViewHolderForAdapterPosition(position)?.itemView?.requestFocus() }
    }

    /** Called by [page] when it has loaded the values of [preference], to open its panel again if it was open before a width change. */
    fun onValuesLoaded(preference: ListPreference, page: BasePreferenceFragment) {
        if (preference.key != pendingValuePanelKey || page !== pageFragment) return
        openValuePanel(preference, page)
    }

    // Picks the value at [index], if the setting's change listener takes it, as the list dialog does
    private fun pickValue(index: Int) {
        val preference = valuePanel?.preference ?: return
        val value = preference.entryValues?.getOrNull(index)?.toString() ?: return
        closeValuePanel()
        if (preference.callChangeListener(value)) {
            preference.value = value
        }
    }

    private fun closeValuePanel() {
        val panel = valuePanel ?: return
        valuePanel = null
        binding.settingsValuePanel.isVisible = false
        binding.settingsValuePanel.adapter = null
        binding.settingsSides.isInvisible = false
        updateTitle()
        updateHintSet()
        panel.page.focusRow(panel.preference)
    }

    /**
     * Back closes the value panel first, then a page the open page opened, wherever the focus is: a page with nothing
     * to focus leaves it on the main page. On two sides it then moves the keys from the open page to the main page,
     * and from there leaves Settings. On one side it goes from the open page to the
     * main page, unless Settings was started on that page.
     */
    private fun goBack() {
        val fragmentManager = supportFragmentManager
        val focus = currentFocus
        when {
            valuePanel != null -> closeValuePanel()
            fragmentManager.backStackEntryCount > 0 -> {
                fragmentManager.popBackStackImmediate()
                focusPage(pageFragment)
            }
            isTwoSides && focus != null && isOnPageSide(focus) -> mainFragment?.focusPageRow(openPage)
            !isTwoSides && pageFragment != null && !isEntryPage -> closeRootPage()
            else -> finish()
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (super.dispatchKeyEvent(event)) return true
        if (!isTwoSides || event.action != KeyEvent.ACTION_DOWN) return false
        val focus = currentFocus ?: return false
        // Toward the side the main page is on, which is the right in right-to-left layouts
        val isRtl = binding.root.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val towardMain = when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT -> !isRtl
            KeyEvent.KEYCODE_DPAD_RIGHT -> isRtl
            else -> return false
        }
        return when {
            towardMain && isOnPageSide(focus) -> {
                mainFragment?.focusPageRow(openPage)
                true
            }
            !towardMain && isOnMainSide(focus) -> {
                focusPage(pageFragment)
                true
            }
            else -> false
        }
    }

    // While keys are in use, the focus goes to the first row of the page, or into a Compose page
    private fun focusPage(page: Fragment?) {
        when (page) {
            null -> return
            is BasePreferenceFragment -> page.focusRow()
            else -> page.view?.doOnLayout { it.requestFocus(View.FOCUS_DOWN) }
        }
    }

    private fun isOnMainSide(view: View) = isInside(view, binding.settingsMainContainer)

    private fun isOnPageSide(view: View) = isInside(view, binding.settingsContainer)

    private fun isInside(view: View, container: View): Boolean {
        var current: View? = view
        while (current != null) {
            if (current === container) return true
            current = current.parent as? View
        }
        return false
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
