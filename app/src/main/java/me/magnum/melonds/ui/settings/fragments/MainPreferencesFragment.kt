package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.core.view.isVisible
import androidx.core.view.updateLayoutParams
import androidx.core.view.updatePaddingRelative
import androidx.lifecycle.lifecycleScope
import androidx.preference.Preference
import androidx.preference.PreferenceGroup
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.emulator.cover.CoverScreenSupport
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.rows.TerminalRowLayout
import me.magnum.melonds.ui.settings.rows.useMonoFontForWords
import javax.inject.Inject

private const val ITEM_FONT_DP = 14f
private const val ITEM_SPACING_EM = 0.04f

/** The list of pages; beside the open page its rows are one line menu items, and the open page's is a filled block. */
@AndroidEntryPoint
class MainPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var builtInPanels: BuiltInPanels
    @Inject lateinit var coverScreenSupport: CoverScreenSupport

    private val companionRow get() = findPageRow(preferenceScreen, CompanionPreferencesFragment::class.java.name)!!

    override val groupLabelInset = 0

    // In the gap beside the menu, so the bar never crosses the open page's block
    override val scrollBarRoom get() = if (settingsActivity.isTwoSides) settingsActivity.menuScrollBarRoom else 0

    override fun getTitle() = getString(R.string.settings)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_main, rootKey)
        companionRow.isVisible = builtInPanels.getBottomPanelId() != null || coverScreenSupport.isKnown
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        if (companionRow.isVisible) return
        // Only ever added, so a device without a cover screen never sees it; the rows' stable ids keep the focus
        viewLifecycleOwner.lifecycleScope.launch {
            if (coverScreenSupport.await()) companionRow.isVisible = true
        }
    }

    override fun onBindRow(row: TerminalRowLayout, preference: Preference) {
        val isMenuItem = settingsActivity.isTwoSides
        val padding = resources.getDimensionPixelSize(if (isMenuItem) R.dimen.terminal_menu_item_padding else R.dimen.terminal_menu_row_padding)
        row.updatePaddingRelative(start = padding, end = padding)
        row.minimumHeight = resources.getDimensionPixelSize(if (isMenuItem) R.dimen.terminal_menu_item_height else R.dimen.terminal_menu_row_min_height)
        val iconSize = resources.getDimensionPixelSize(if (isMenuItem) R.dimen.terminal_menu_item_icon_size else R.dimen.terminal_menu_row_icon_size)
        val iconGap = resources.getDimensionPixelSize(if (isMenuItem) R.dimen.terminal_menu_item_icon_gap else R.dimen.terminal_menu_row_icon_gap)
        row.findViewById<View>(android.R.id.icon).updateLayoutParams<ViewGroup.MarginLayoutParams> {
            width = iconSize
            height = iconSize
            marginEnd = iconGap
        }
        row.isMenuItem = isMenuItem
        row.isActivated = isMenuItem && preference.fragment == settingsActivity.openPage
        if (!isMenuItem) return
        row.findViewById<View>(android.R.id.summary).isVisible = false
        row.findViewById<TextView>(android.R.id.title).apply {
            // Screen readers spell out some words in capitals
            contentDescription = preference.title
            text = preference.title?.toString()?.terminalCaps()
            useMonoFontForWords(settingsActivity.menuItemWidth - 2 * padding - iconSize - iconGap, ITEM_FONT_DP, ITEM_SPACING_EM)
        }
    }

    /** Whether the menu has an item for the page of class [pageClassName]. */
    fun hasPageRow(pageClassName: String): Boolean = findPageRow(preferenceScreen, pageClassName) != null

    /** Puts the focus on the row that opens the page of class [pageClassName], or on the first row if none does. */
    fun focusPageRow(pageClassName: String?) {
        focusRow(pageClassName?.let { findPageRow(preferenceScreen, it) })
    }

    private fun findPageRow(group: PreferenceGroup, pageClassName: String): Preference? {
        for (i in 0 until group.preferenceCount) {
            val preference = group.getPreference(i)
            if (preference.fragment == pageClassName) return preference
            if (preference is PreferenceGroup) findPageRow(preference, pageClassName)?.let { return it }
        }
        return null
    }
}
