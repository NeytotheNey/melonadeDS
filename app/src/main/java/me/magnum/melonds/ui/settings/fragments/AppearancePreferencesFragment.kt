package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.View
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.SwitchPreference
import com.google.android.material.color.DynamicColors
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.backup.SettingsBackupManager
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.settings.SettingsBackupLauncher
import javax.inject.Inject

@AndroidEntryPoint
class AppearancePreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var settingsBackupManager: SettingsBackupManager
    @Inject lateinit var builtInPanels: BuiltInPanels
    @Inject lateinit var companionApps: CompanionApps
    @Inject lateinit var settingsRepository: SettingsRepository

    private val settingsBackupLauncher = SettingsBackupLauncher(this) { settingsBackupManager }

    override fun getTitle() = getString(R.string.settings_appearance_and_backup)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_appearance, rootKey)

        val dynamicColorsPreference = findPreference<SwitchPreference>(PreferenceKeys.DYNAMIC_COLORS)!!
        // Dynamic colors are not supported by every Android 12 device, so this can't be decided from the API level alone
        dynamicColorsPreference.isVisible = DynamicColors.isDynamicColorAvailable()

        val gbaGameScreenPreference = findPreference<ListPreference>(PreferenceKeys.GBA_GAME_SCREEN)!!
        val hasTwoPanels = builtInPanels.getBottomPanelId() != null
        gbaGameScreenPreference.isVisible = hasTwoPanels
        // A value the list does not have, such as an older build's, reads as the top screen
        if (gbaGameScreenPreference.entry == null) {
            gbaGameScreenPreference.setValueIndex(0)
        }

        // Off until its list is loaded, as its dialog needs one
        findPreference<ListPreference>(PreferenceKeys.COMPANION_APP)!!.apply {
            isVisible = hasTwoPanels
            isEnabled = false
        }

        findPreference<Preference>("backup_settings")?.setOnPreferenceClickListener {
            settingsBackupLauncher.launchBackup()
            true
        }
        findPreference<Preference>("restore_settings")?.setOnPreferenceClickListener {
            settingsBackupLauncher.launchRestore()
            true
        }
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        val companionAppPreference = findPreference<ListPreference>(PreferenceKeys.COMPANION_APP)!!
        if (companionAppPreference.isVisible) {
            viewLifecycleOwner.lifecycleScope.launch {
                showCompanionApps(companionAppPreference, withContext(Dispatchers.IO) { companionApps.getChoices() })
            }
        }
    }

    override fun onResume() {
        super.onResume()
        // Here, as the palette is picked on its own page
        findPreference<Preference>(PreferenceKeys.PIXEL_PALETTE)!!.setSummary(settingsRepository.getPixelPalette().displayNameRes)
    }

    private fun showCompanionApps(preference: ListPreference, apps: List<CompanionApps.App>) {
        preference.entries = (listOf(getString(R.string.none)) + apps.map { it.name }).toTypedArray()
        preference.entryValues = (listOf("") + apps.map { it.packageName }).toTypedArray()
        // The chosen app is gone
        if (preference.entry == null) {
            preference.setValueIndex(0)
        }
        preference.summary = getString(R.string.companion_app_summary)
        preference.isEnabled = true
        (requireActivity() as SettingsActivity).onValuesLoaded(preference, this)
    }
}
