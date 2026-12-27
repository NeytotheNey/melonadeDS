package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.View
import androidx.annotation.StringRes
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.SwitchPreference
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.TerminalEffects
import me.magnum.melonds.impl.backup.SettingsBackupManager
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.ui.emulator.cover.awaitCoverScreenSupport
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.settings.SettingsBackupLauncher
import javax.inject.Inject

@AndroidEntryPoint
class AppearancePreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var settingsBackupManager: SettingsBackupManager
    @Inject lateinit var builtInPanels: BuiltInPanels
    @Inject lateinit var companionApps: CompanionApps

    private val settingsBackupLauncher = SettingsBackupLauncher(this) { settingsBackupManager }

    override val hasDividers = true

    override fun getTitle() = getString(R.string.settings_appearance_and_backup)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_appearance, rootKey)

        findPreference<ListPreference>(PreferenceKeys.TERMINAL_EFFECTS)!!.summaryProvider = Preference.SummaryProvider<ListPreference> {
            getString(TerminalEffects.fromPreferenceValue(it.value).summaryRes)
        }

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

        // Hidden until the system says that the device has a cover screen for it
        findPreference<SwitchPreference>(PreferenceKeys.COVER_MASCOT)!!.isVisible = false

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
        viewLifecycleOwner.lifecycleScope.launch {
            if (awaitCoverScreenSupport()) {
                findPreference<SwitchPreference>(PreferenceKeys.COVER_MASCOT)!!.isVisible = true
            }
        }
    }

    @get:StringRes
    private val TerminalEffects.summaryRes: Int
        get() = when (this) {
            TerminalEffects.FULL -> R.string.terminal_effects_full_summary
            TerminalEffects.LOW -> R.string.terminal_effects_low_summary
            TerminalEffects.OFF -> R.string.terminal_effects_off_summary
        }

    override fun getValueIcons(preference: ListPreference): List<Any?>? {
        if (preference.key != PreferenceKeys.COMPANION_APP) return null
        return preference.entryValues.map { value -> if (value.isEmpty()) null else CompanionApps.Icon(value.toString()) }
    }

    private fun showCompanionApps(preference: ListPreference, apps: List<CompanionApps.App>) {
        preference.entries = (listOf(getString(R.string.none), getString(R.string.rind)) + apps.map { it.name }).toTypedArray()
        preference.entryValues = (listOf("", CompanionApps.MASCOT) + apps.map { it.packageName }).toTypedArray()
        // The chosen app is gone
        if (preference.entry == null) {
            preference.setValueIndex(0)
        }
        preference.summaryProvider = Preference.SummaryProvider<ListPreference> {
            getString(if (it.value == CompanionApps.MASCOT) R.string.companion_mascot_summary else R.string.companion_app_summary, it.entry)
        }
        preference.isEnabled = true
        (requireActivity() as SettingsActivity).onValuesLoaded(preference, this)
    }
}
