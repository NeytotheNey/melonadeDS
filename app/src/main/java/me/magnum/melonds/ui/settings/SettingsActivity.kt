package me.magnum.melonds.ui.settings

import android.animation.ValueAnimator
import android.content.res.Configuration
import android.graphics.Color
import android.os.Bundle
import android.os.SystemClock
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import android.widget.LinearLayout
import androidx.activity.OnBackPressedCallback
import androidx.activity.SystemBarStyle
import androidx.activity.enableEdgeToEdge
import androidx.appcompat.app.AppCompatActivity
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.ComposeView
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
import androidx.recyclerview.widget.RecyclerView
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.databinding.ActivitySettingsBinding
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.ui.common.isControllerConnected
import me.magnum.melonds.ui.common.observeControllerConnected
import me.magnum.melonds.ui.common.terminal.TerminalColors
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalColors
import me.magnum.melonds.ui.common.terminal.terminalMotion
import me.magnum.melonds.ui.settings.fragments.AppearancePreferencesFragment
import me.magnum.melonds.ui.settings.fragments.BasePreferenceFragment
import me.magnum.melonds.ui.settings.fragments.CustomFirmwarePreferencesFragment
import me.magnum.melonds.ui.settings.fragments.MainPreferencesFragment
import me.magnum.melonds.ui.settings.fragments.VideoPreferencesFragment
import me.magnum.melonds.ui.settings.rows.TerminalPanelDrawable
import me.magnum.melonds.ui.settings.rows.ValuePanelAdapter
import me.magnum.melonds.ui.settings.rows.afterRowsLaidOut
import me.magnum.melonds.ui.settings.rows.dpPx
import me.magnum.melonds.ui.settings.rows.linePx
import me.magnum.melonds.ui.settings.rows.pickValueAt
import me.magnum.melonds.ui.settings.rows.useThinScrollBar
import me.magnum.melonds.utils.VulkanSupport
import javax.inject.Inject

// The keys that bring the focus back after a touch
private val FOCUS_KEYS = setOf(
    KeyEvent.KEYCODE_DPAD_UP,
    KeyEvent.KEYCODE_DPAD_DOWN,
    KeyEvent.KEYCODE_DPAD_LEFT,
    KeyEvent.KEYCODE_DPAD_RIGHT,
    KeyEvent.KEYCODE_DPAD_CENTER,
    KeyEvent.KEYCODE_ENTER,
    KeyEvent.KEYCODE_TAB,
)

/** The settings pages under a header, as the main page beside the open one in a wide window and one page in a narrow window. */
@AndroidEntryPoint
class SettingsActivity : AppCompatActivity(), PreferenceFragmentCompat.OnPreferenceStartFragmentCallback {

    companion object {
        const val KEY_ENTRY_POINT = "entry_point"

        const val CUSTOM_FIRMWARE_ENTRY_POINT = "custom_firmware_entry_point"

        private const val KEY_OPEN_PAGE = "open_page"
        private const val KEY_IS_ENTRY_PAGE = "is_entry_page"
        private const val KEY_VALUE_PANEL = "value_panel"
        private const val KEY_FOCUSED_ROW = "focused_row"
        private const val KEY_IS_FOCUS_ON_PAGE = "is_focus_on_page"

        private const val HINTS_GAP_DP = 10f

        // The strip of the gap beside the menu that its scroll bar is in
        private const val MENU_SCROLL_BAR_DP = 8f
    }

    @Inject
    lateinit var settingsRepository: SettingsRepository

    private lateinit var binding: ActivitySettingsBinding

    /** The look Settings is drawn in; it follows a change on the Appearance page at once. */
    var style by mutableStateOf(TerminalStyle())
        private set

    /** The colors of [style] in the theme of this configuration. */
    lateinit var colors: TerminalColors
        private set

    /** Whether the theme the app shows now is the dark one. */
    val isDark get() = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES

    private lateinit var sizes: SettingsSizes

    /** The width of the menu's items beside the open page, in pixels. */
    val menuItemWidth get() = binding.root.dpPx(sizes.menuWidth.toFloat())

    /** The room for the menu's scroll bar beside its items, in pixels. */
    val menuScrollBarRoom get() = binding.root.dpPx(MENU_SCROLL_BAR_DP)

    /** Whether the window is wide enough for the main page and the open page side by side. */
    val isTwoSides get() = sizes.isTwoSides

    /** The class of the page opened from the main page, under any pages it opened itself. */
    var openPage: String? = null
        private set

    // The page the activity was started on, which Back on a narrow window leaves Settings from
    private var isEntryPage = false

    /** A list setting whose values the panel shows, and the page it is on. */
    private class ValuePanel(val preference: ListPreference, val page: BasePreferenceFragment)

    private var valuePanel: ValuePanel? = null

    // The list setting whose panel was open before a width change, until its page loads its values, another panel opens or the page changes
    private var pendingValuePanelKey: String? = null

    // When the focus was placed because keys came into use; the press that did it must not move it on
    private var focusPlacedAt = 0L

    // The Left or Right that moved the focus to the other side, while it is held; its repeats must not change the row it landed on, also when Up or Down goes down or up meanwhile
    private var heldSideKey: Int? = null

    private var headerTitle by mutableStateOf(SettingsTitle(""))
    private var hintSet by mutableStateOf(SettingsHintSet.PAGE)

    // Asks each time, since the system bars are also set up again on some configuration changes
    private val barStyle = SystemBarStyle.auto(Color.TRANSPARENT, Color.TRANSPARENT) { isDark }

    private val touchModeListener = ViewTreeObserver.OnTouchModeChangeListener { isInTouchMode ->
        // Before the hints, whose appearance lays the lists out again
        if (!isInTouchMode && currentFocus == null && valuePanel == null) {
            focusPlacedAt = SystemClock.uptimeMillis()
            focusStart()
        }
        updateHints()
    }
    private val focusListener = ViewTreeObserver.OnGlobalFocusChangeListener { _, _ -> updateHintSet() }

    private val mainFragment get() = supportFragmentManager.findFragmentById(R.id.settings_main_container) as? MainPreferencesFragment
    private val pageFragment get() = supportFragmentManager.findFragmentById(R.id.settings_container)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // For the renderer list on the Display page, usually done before the player opens it
        VulkanSupport.start()
        sizes = resources.configuration.let { SettingsSizes(it.screenWidthDp, it.screenHeightDp) }
        openPage = savedInstanceState?.getString(KEY_OPEN_PAGE)
        isEntryPage = savedInstanceState?.getBoolean(KEY_IS_ENTRY_PAGE) ?: false

        binding = ActivitySettingsBinding.inflate(layoutInflater)
        // Before the content, so its first frame has the player's colors
        applyStyle(settingsRepository.getTerminalStyle())
        enableEdgeToEdge(barStyle, barStyle)
        setContentView(binding.root)
        setUpChrome()
        setUpSides()
        ViewCompat.setOnApplyWindowInsetsListener(binding.root) { _, windowInsets -> applyInsets(windowInsets) }
        // The page's panel already ends above the system bars
        ViewCompat.setOnApplyWindowInsetsListener(binding.settingsContainer) { _, windowInsets ->
            windowInsets.inset(0, 0, 0, windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout()).bottom)
        }
        binding.root.viewTreeObserver.addOnTouchModeChangeListener(touchModeListener)
        binding.root.viewTreeObserver.addOnGlobalFocusChangeListener(focusListener)
        // The window's touch mode is only known once the views are attached to it
        binding.root.doOnAttach {
            updateHints()
            lifecycleScope.launch { observeControllerConnected().collect { updateHints() } }
        }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() = goBack()
        })
        supportFragmentManager.addOnBackStackChangedListener {
            pendingValuePanelKey = null
            updateSides()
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
            // Keys start on the main page unless Settings was opened on a page, posted since the pages have no views before the activity starts
            binding.root.post { focusStart() }
        }

        savedInstanceState?.let(::restoreFocus)

        // A list setting's panel stays open through a width change, also when its values load later
        savedInstanceState?.getString(KEY_VALUE_PANEL)?.let { key ->
            val page = pageFragment as? BasePreferenceFragment
            val preference = page?.findPreference<ListPreference>(key)
            if (preference != null && preference.isVisible) {
                if (preference.entries != null) openValuePanel(preference, page) else pendingValuePanelKey = key
            }
        }

        lifecycleScope.launch {
            settingsRepository.observeTerminalStyle().collect {
                val hasNewColors = it.accent != style.accent || it.manila != style.manila
                applyStyle(it)
                if (hasNewColors) refreshRows()
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(KEY_OPEN_PAGE, openPage)
        outState.putBoolean(KEY_IS_ENTRY_PAGE, isEntryPage)
        outState.putString(KEY_VALUE_PANEL, valuePanel?.preference?.key ?: pendingValuePanelKey)
        saveFocus(outState)
    }

    // A theme change draws the activity again; the rows have no ids, so the system can't restore their focus
    private fun saveFocus(outState: Bundle) {
        val focus = currentFocus ?: return
        val isOnPage = isOnPageSide(focus)
        val page = (if (isOnPage) pageFragment else mainFragment) as? BasePreferenceFragment
        page?.focusedPosition()?.let {
            outState.putInt(KEY_FOCUSED_ROW, it)
            outState.putBoolean(KEY_IS_FOCUS_ON_PAGE, isOnPage)
        }
    }

    private fun restoreFocus(savedInstanceState: Bundle) {
        val position = savedInstanceState.getInt(KEY_FOCUSED_ROW, RecyclerView.NO_POSITION)
        if (position == RecyclerView.NO_POSITION) return
        // The pages have no views before the activity starts
        binding.root.post {
            if (valuePanel != null) return@post
            val wasOnPage = savedInstanceState.getBoolean(KEY_IS_FOCUS_ON_PAGE)
            when {
                wasOnPage -> (pageFragment as? BasePreferenceFragment)?.focusPosition(position)
                binding.settingsMainContainer.isVisible -> mainFragment?.focusPosition(position)
                // The window got too narrow for the menu beside the page
                else -> focusPage(pageFragment)
            }
        }
    }

    override fun onDestroy() {
        binding.root.viewTreeObserver.removeOnTouchModeChangeListener(touchModeListener)
        binding.root.viewTreeObserver.removeOnGlobalFocusChangeListener(focusListener)
        super.onDestroy()
    }

    private fun setUpChrome() {
        binding.settingsHeader.setThemedContent { SettingsHeader(headerTitle, sizes, onBack = { onBackPressedDispatcher.onBackPressed() }) }
        binding.settingsHints.setThemedContent { SettingsHints(hintSet, sizes) }
        if (sizes.hasPreviewColumn) binding.settingsPreviewColumn.setThemedContent { AppearancePreviewColumn() }
        if (sizes.hasPreviewCard) binding.settingsPreviewCard.setThemedContent { AppearancePreviewCard(sizes.hasResumeInCard) }
    }

    private fun ComposeView.setThemedContent(content: @Composable () -> Unit) = setContent { SettingsTheme(this@SettingsActivity, content) }

    private fun setUpSides() {
        val padding = binding.root.dpPx(sizes.pagePadding.toFloat())
        val verticalPadding = binding.root.dpPx(sizes.pagePaddingVertical.toFloat())
        binding.settingsContainer.setPadding(padding, verticalPadding, padding, verticalPadding)
        binding.settingsValuePanel.setPadding(padding, verticalPadding, padding, verticalPadding)

        val gap = binding.root.dpPx(sizes.gap.toFloat())
        binding.settingsPreviewColumn.updateLayoutParams<ViewGroup.MarginLayoutParams> { marginStart = gap }
        if (!isTwoSides) return
        binding.settingsMainContainer.updateLayoutParams<LinearLayout.LayoutParams> {
            width = menuItemWidth + menuScrollBarRoom
            weight = 0f
        }
        binding.settingsPageSide.updateLayoutParams<ViewGroup.MarginLayoutParams> { marginStart = gap - menuScrollBarRoom }
    }

    private fun applyInsets(windowInsets: WindowInsetsCompat): WindowInsetsCompat {
        val insets = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout())
        binding.settingsHeader.updatePadding(left = insets.left, top = insets.top, right = insets.right)
        binding.settingsHints.updatePadding(left = insets.left, right = insets.right, bottom = insets.bottom)

        // Under the panels is the hints' line, or the screen's bottom edge
        val hasHints = binding.settingsHints.isVisible
        val bottom = if (hasHints) binding.root.dpPx(HINTS_GAP_DP) else insets.bottom + binding.root.dpPx(sizes.bottomMargin.toFloat())
        val side = binding.root.dpPx(sizes.sideMargin.toFloat())
        listOf(binding.settingsSides, binding.settingsValuePanel).forEach { view ->
            view.updateLayoutParams<ViewGroup.MarginLayoutParams> {
                leftMargin = insets.left + side
                rightMargin = insets.right + side
            }
        }
        binding.settingsPageSide.updateLayoutParams<ViewGroup.MarginLayoutParams> { bottomMargin = bottom }
        binding.settingsPreviewColumn.updateLayoutParams<ViewGroup.MarginLayoutParams> { bottomMargin = bottom }
        binding.settingsValuePanel.updateLayoutParams<ViewGroup.MarginLayoutParams> { bottomMargin = bottom }

        // The menu scrolls behind the system bars and takes the bottom inset itself, unless the hints are under it
        return windowInsets.inset(insets.left, insets.top, insets.right, if (hasHints) insets.bottom else 0)
    }

    /** Takes [newStyle]; the rows of the pages keep their colors until they are bound again. */
    private fun applyStyle(newStyle: TerminalStyle) {
        style = newStyle
        colors = terminalColors(isDark, newStyle.accent, newStyle.manila)
        window.setBackgroundDrawable(colors.ground.toArgb().toDrawable())
        listOf(binding.settingsContainer, binding.settingsValuePanel).forEach {
            it.background = TerminalPanelDrawable(colors.line.toArgb(), it.dpPx(sizes.panelCut.toFloat()).toFloat(), it.linePx)
        }
        binding.settingsValuePanel.useThinScrollBar(colors)
    }

    private fun refreshRows() {
        supportFragmentManager.fragments.forEach { (it as? BasePreferenceFragment)?.refreshRows() }
    }

    // The hints show only while keys are in use or a controller is connected and never in a narrow window, and take the bottom inset from the pages while they show
    private fun updateHints() {
        val showsHints = isTwoSides && (!binding.root.isInTouchMode || isControllerConnected())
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
            isOnMainSide(focus) -> SettingsHintSet.MAIN_SIDE
            focus.getTag(R.id.terminal_row_adjustable) == true -> SettingsHintSet.PAGE_ADJUST
            else -> SettingsHintSet.PAGE
        }
    }

    // Two sides show both containers; one side shows the open page, or the main page while none is open
    private fun updateSides() {
        val hasPage = pageFragment != null
        binding.settingsMainContainer.isVisible = isTwoSides || !hasPage
        binding.settingsPageSide.isVisible = hasPage
        val isAppearanceOpen = pageFragment is AppearancePreferencesFragment
        binding.settingsPreviewColumn.isVisible = sizes.hasPreviewColumn && isAppearanceOpen
        binding.settingsPreviewCard.isVisible = sizes.hasPreviewCard && isAppearanceOpen
    }

    private fun updateTitle() {
        val pageTitle = (pageFragment as? PreferenceFragmentTitleProvider)?.getTitle()
        val settings = getString(R.string.settings).terminalCaps()
        val panel = valuePanel
        headerTitle = when {
            panel != null -> {
                val panelPage = (panel.page as? PreferenceFragmentTitleProvider)?.getTitle()
                SettingsTitle(panel.preference.title?.toString().orEmpty(), panelPage, isPage = !isTwoSides)
            }
            isTwoSides -> SettingsTitle(settings, pageTitle.takeUnless { isPageNamedInMenu() })
            pageTitle != null -> SettingsTitle(pageTitle, isPage = true)
            else -> SettingsTitle(settings)
        }
    }

    // The menu marks the open page, but not one opened from that page or by another screen
    private fun isPageNamedInMenu(): Boolean {
        val page = openPage ?: return false
        return supportFragmentManager.backStackEntryCount == 0 && mainFragment?.hasPageRow(page) == true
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
        // A page that loads its rows later can't take the focus yet; it then waits on the open page's menu row, not on the first one, where Right would open another page
        if (isTwoSides) mainFragment?.focusPageRow(openPage)
        supportFragmentManager.commit {
            if (isMotionOn()) setCustomAnimations(R.anim.fragment_translate_enter_push, R.anim.fragment_translate_exit_push, R.anim.fragment_translate_enter_pop, R.anim.fragment_translate_exit_pop)
            replace(R.id.settings_container, fragment)
            addToBackStack(null)
        }
        supportFragmentManager.executePendingTransactions()
        focusPage(fragment)
    }

    // Pages change at once with Effects off
    private fun isMotionOn() = terminalMotion(style.effects, if (ValueAnimator.areAnimatorsEnabled()) 1f else 0f).wipes

    // A page of the main page replaces the open page and the pages it opened
    private fun openRootPage(fragment: Fragment, animate: Boolean) {
        pendingValuePanelKey = null
        supportFragmentManager.popBackStackImmediate(null, FragmentManager.POP_BACK_STACK_INCLUSIVE)
        supportFragmentManager.commitNow {
            if (animate && isMotionOn()) setCustomAnimations(R.anim.fragment_translate_enter_push, R.anim.fragment_translate_exit_push)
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
        list.adapter = ValuePanelAdapter(entries, page.getValueIcons(preference), checked, colors, ::pickValue)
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

    private fun pickValue(index: Int) {
        val preference = valuePanel?.preference ?: return
        closeValuePanel()
        preference.pickValueAt(index)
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

    /** Back steps out from the value panel to the pages and then out of Settings, in the order in docs/code-notes.md ("App screens"). */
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
        if (event.action == KeyEvent.ACTION_DOWN && event.eventTime <= focusPlacedAt && event.keyCode in FOCUS_KEYS) return true
        if (event.keyCode == heldSideKey) {
            if (event.action == KeyEvent.ACTION_DOWN && event.repeatCount > 0) return true
            heldSideKey = null
        }
        if (super.dispatchKeyEvent(event)) return true
        if (!isTwoSides || event.action != KeyEvent.ACTION_DOWN) return false
        val focus = currentFocus ?: return false
        when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_UP -> return isOtherSideNext(focus, View.FOCUS_UP)
            KeyEvent.KEYCODE_DPAD_DOWN -> return isOtherSideNext(focus, View.FOCUS_DOWN)
        }
        // Toward the side the main page is on, which is the right in right-to-left layouts
        val isRtl = binding.root.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val towardMain = when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT -> !isRtl
            KeyEvent.KEYCODE_DPAD_RIGHT -> isRtl
            else -> return false
        }
        return when {
            towardMain && isOnPageSide(focus) -> {
                heldSideKey = event.keyCode
                mainFragment?.focusPageRow(openPage)
                true
            }
            !towardMain && isOnMainSide(focus) -> {
                heldSideKey = event.keyCode
                // The open page's row is the activated one; any other row opens its own page first, as A does
                if (focus.isActivated) focusPage(pageFragment) else focus.performClick()
                true
            }
            else -> false
        }
    }

    // Past the first or last row of a side, Android's focus search goes on to the other side; only Left and Right may do that
    private fun isOtherSideNext(focus: View, direction: Int): Boolean {
        val next = focus.focusSearch(direction) ?: return false
        return isOnMainSide(focus) && isOnPageSide(next) || isOnPageSide(focus) && isOnMainSide(next)
    }

    // Keys start on the main page, at the open page's row, unless Settings was opened on a page or the main page is hidden
    private fun focusStart() {
        val page = pageFragment
        if (page == null || (isTwoSides && !isEntryPage)) mainFragment?.focusPageRow(openPage) else focusPage(page)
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
}
