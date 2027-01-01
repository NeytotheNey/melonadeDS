package me.magnum.melonds.ui.settings.fragments

import android.content.Intent
import android.os.Bundle
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.SeekBarPreference
import androidx.preference.SwitchPreference
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.common.vibration.TouchVibrator
import me.magnum.melonds.domain.model.input.ControllerStyle
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.inputsetup.ControllerProfilesActivity
import me.magnum.melonds.ui.layouts.LayoutListActivity
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.preferences.PageListPreference
import javax.inject.Inject

@AndroidEntryPoint
class InputPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var vibrator: TouchVibrator

    private lateinit var softInputBehaviourPreference: PageListPreference
    private lateinit var controllerStylePreference: PageListPreference

    override fun getTitle() = getString(R.string.settings_controls)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_input, rootKey)
        softInputBehaviourPreference = findPreference("soft_input_behaviour")!!
        controllerStylePreference = findPreference(PreferenceKeys.INPUT_CONTROLLER_STYLE)!!
        // For the row's summary only, since the style is picked on its own page
        controllerStylePreference.entries = ControllerStyle.entries.map { getString(it.displayNameRes) }.toTypedArray()
        controllerStylePreference.entryValues = ControllerStyle.entries.map { it.toPreferenceValue() }.toTypedArray()
        val touchVibratePreference = findPreference<SwitchPreference>("input_touch_haptic_feedback_enabled")!!
        val vibrationStrengthPreference = findPreference<SeekBarPreference>("input_touch_haptic_feedback_strength")!!
        val keyMappingPreference = findPreference<Preference>("input_key_mapping")!!
        val layoutsPreference = findPreference<Preference>("input_layouts")!!
        val gbaLayoutsPreference = findPreference<Preference>("input_gba_layouts")!!

        if (!vibrator.supportsVibration()) {
            touchVibratePreference.isVisible = false
        }
        vibrationStrengthPreference.isVisible = false
        updateGroupVisibility(findPreference<PreferenceCategory>(PreferenceKeys.CATEGORY_CONTROLS_VIBRATION)!!)

        vibrationStrengthPreference.setOnPreferenceChangeListener { _, newValue ->
            val strength = newValue as Int
            vibrator.performTouchHapticFeedback(strength)
            true
        }
        keyMappingPreference.setOnPreferenceClickListener {
            val intent = Intent(requireContext(), ControllerProfilesActivity::class.java)
            startActivity(intent)
            true
        }
        layoutsPreference.setOnPreferenceClickListener {
            openLayoutList(RomSystem.DS)
            true
        }
        gbaLayoutsPreference.setOnPreferenceClickListener {
            openLayoutList(RomSystem.GBA)
            true
        }
    }

    private fun openLayoutList(system: RomSystem) {
        val intent = Intent(requireContext(), LayoutListActivity::class.java)
        intent.putExtra(LayoutListActivity.KEY_SYSTEM, system)
        startActivity(intent)
    }

    override fun onResume() {
        super.onResume()
        // Set proper value for soft input behaviour preference since the value is not updated when returning from the fragment
        softInputBehaviourPreference.value = softInputBehaviourPreference.sharedPreferences?.getString(softInputBehaviourPreference.key, "hide_system_buttons_when_controller_connected")
        controllerStylePreference.value = controllerStylePreference.sharedPreferences?.getString(controllerStylePreference.key, ControllerStyle.DEFAULT.toPreferenceValue())
    }
}