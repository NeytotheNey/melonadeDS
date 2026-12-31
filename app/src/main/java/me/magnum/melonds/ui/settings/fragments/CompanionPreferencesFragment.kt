package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.View
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceGroup
import androidx.preference.SwitchPreference
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.system.CompanionApps
import me.magnum.melonds.ui.emulator.cover.CoverScreenSupport
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import javax.inject.Inject

/** What shows on the screen that a game leaves free; MainPreferencesFragment hides it on a device without one. */
@AndroidEntryPoint
class CompanionPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private companion object {
        const val KEY_IS_COMPANION_APP_FOCUSED = "is_companion_app_focused"
    }

    @Inject lateinit var builtInPanels: BuiltInPanels
    @Inject lateinit var companionApps: CompanionApps
    @Inject lateinit var coverScreenSupport: CoverScreenSupport

    override fun getTitle() = getString(R.string.settings_companion)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_companion, rootKey)

        val hasTwoPanels = builtInPanels.getBottomPanelId() != null
        findPreference<SwitchPreference>(PreferenceKeys.GAME_PANELS)!!.isVisible = hasTwoPanels
        // Off until its list is loaded, as its panel needs one
        findPreference<ListPreference>(PreferenceKeys.COMPANION_APP)!!.apply {
            isVisible = hasTwoPanels
            isEnabled = false
        }
        findPreference<SwitchPreference>(PreferenceKeys.COVER_MASCOT)!!.isVisible = coverScreenSupport.isKnown
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        val companionAppPreference = findPreference<ListPreference>(PreferenceKeys.COMPANION_APP)!!
        if (companionAppPreference.isVisible) {
            val wasFocused = savedInstanceState?.getBoolean(KEY_IS_COMPANION_APP_FOCUSED) == true
            viewLifecycleOwner.lifecycleScope.launch {
                showCompanionApps(companionAppPreference, withContext(Dispatchers.IO) { companionApps.getChoices() })
                // It refused the focus that SettingsActivity gave back while it was off
                if (wasFocused) focusRow(companionAppPreference)
            }
        }
        viewLifecycleOwner.lifecycleScope.launch {
            if (coverScreenSupport.await()) {
                findPreference<SwitchPreference>(PreferenceKeys.COVER_MASCOT)!!.isVisible = true
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        val focusedPosition = focusedPosition() ?: return
        val rows = listView.adapter as? PreferenceGroup.PreferencePositionCallback
        outState.putBoolean(KEY_IS_COMPANION_APP_FOCUSED, rows?.getPreferenceAdapterPosition(PreferenceKeys.COMPANION_APP) == focusedPosition)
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
        settingsActivity.onValuesLoaded(preference, this)
    }
}
