package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import androidx.preference.Preference
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.rows.PixelIconView
import me.magnum.melonds.ui.settings.rows.PixelRowLayout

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

    override fun getTitle() = getString(R.string.settings)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_main, rootKey)
    }

    override fun onBindPixelRow(row: PixelRowLayout, preference: Preference) {
        PAGE_ICONS[preference.fragment]?.let { row.findViewById<PixelIconView>(R.id.pixel_icon)?.icon = it }
    }
}
