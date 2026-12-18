package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.View
import androidx.core.view.isVisible
import androidx.preference.Preference
import androidx.preference.PreferenceGroup
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.settings.rows.PixelIconView
import me.magnum.melonds.ui.settings.rows.PixelRowLayout

/** The list of pages; on the left side of two-side Settings its rows are compact and the open page's row keeps the band. */
@AndroidEntryPoint
class MainPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private companion object {
        // Each page's pixel icon, by the class of the page
        val PAGE_ICONS = mapOf(
            VideoPreferencesFragment::class.java.name to PixelIcons.SETTINGS_DISPLAY,
            InputPreferencesFragment::class.java.name to PixelIcons.SETTINGS_CONTROLS,
            AudioPreferencesFragment::class.java.name to PixelIcons.SETTINGS_AUDIO,
            PerformancePreferencesFragment::class.java.name to PixelIcons.SETTINGS_PERFORMANCE,
            RomsPreferencesFragment::class.java.name to PixelIcons.SETTINGS_LIBRARY,
            SaveFilesPreferencesFragment::class.java.name to PixelIcons.QUICK_SAVE,
            RetroAchievementsPreferencesFragment::class.java.name to PixelIcons.TROPHY,
            CheatsPreferencesFragment::class.java.name to PixelIcons.CHEATS,
            SystemPreferencesFragment::class.java.name to PixelIcons.SETTINGS_SYSTEM,
            AppearancePreferencesFragment::class.java.name to PixelIcons.SETTINGS_APPEARANCE,
            AboutFragment::class.java.name to PixelIcons.SETTINGS_ABOUT,
        )
    }

    private val settingsActivity get() = requireActivity() as SettingsActivity

    override fun getTitle() = getString(R.string.settings)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_main, rootKey)
    }

    override fun onBindPixelRow(row: PixelRowLayout, preference: Preference) {
        PAGE_ICONS[preference.fragment]?.let { row.findViewById<PixelIconView>(R.id.pixel_icon)?.icon = it }
        val isCompact = settingsActivity.isTwoSides
        row.findViewById<PixelIconView>(R.id.pixel_arrow)?.isVisible = !isCompact
        if (isCompact) {
            row.findViewById<View>(android.R.id.summary)?.isVisible = false
        }
        row.minimumHeight = resources.getDimensionPixelSize(if (isCompact) R.dimen.pixel_row_min_height else R.dimen.pixel_page_row_min_height)
        row.showsDivider = row.showsDivider && !isCompact
        row.isActivated = isCompact && preference.fragment == settingsActivity.openPage
    }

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
