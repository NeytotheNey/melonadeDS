package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import androidx.lifecycle.lifecycleScope
import androidx.preference.CheckBoxPreference
import androidx.preference.ListPreference
import androidx.preference.Preference
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.impl.diagnostics.PerformanceOverlaySources
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.preferences.SliderPreference

class PerformanceOverlayPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    override fun getTitle() = getString(R.string.performance_overlay)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_performance_overlay, rootKey)

        findPreference<ListPreference>(PreferenceKeys.PERF_OVERLAY_SCREEN)!!.summaryProvider = Preference.SummaryProvider<ListPreference> {
            getString(R.string.perf_overlay_screen_summary, it.entry ?: "")
        }
        findPreference<ListPreference>(PreferenceKeys.PERF_OVERLAY_LOOK)!!.summaryProvider = Preference.SummaryProvider<ListPreference> {
            getString(if (it.value == "full") R.string.perf_overlay_look_full_summary else R.string.perf_overlay_look_minimal_summary)
        }
        setSliderSummary(findPreference<SliderPreference>(PreferenceKeys.PERF_OVERLAY_OPACITY)!!) {
            getString(R.string.perf_overlay_opacity_value, it)
        }

        // Probed once each time the screen opens, off the main thread as it reads many sysfs files
        val context = requireContext().applicationContext
        lifecycleScope.launch {
            val availability = withContext(Dispatchers.IO) { PerformanceOverlaySources(context).probeAll() }
            showAvailability(availability)
        }
    }

    private fun showAvailability(availability: PerformanceOverlaySources.Availability) {
        showAvailable(PreferenceKeys.PERF_OVERLAY_CPU, availability.isCpuAvailable)
        showAvailable(PreferenceKeys.PERF_OVERLAY_GPU, availability.isGpuAvailable)
        showAvailable(PreferenceKeys.PERF_OVERLAY_RAM, availability.isRamAvailable)

        val temperaturePreference = findPreference<CheckBoxPreference>(PreferenceKeys.PERF_OVERLAY_TEMPERATURE)!!
        when (availability.temperatureSource) {
            PerformanceOverlaySources.TemperatureSource.CPU_SENSOR -> temperaturePreference.setSummary(R.string.perf_overlay_temperature_cpu)
            PerformanceOverlaySources.TemperatureSource.BATTERY -> temperaturePreference.setSummary(R.string.perf_overlay_temperature_battery)
            null -> showAvailable(PreferenceKeys.PERF_OVERLAY_TEMPERATURE, isAvailable = false)
        }
    }

    /** Turns off a monitor this device can't read. */
    private fun showAvailable(key: String, isAvailable: Boolean) {
        if (isAvailable) {
            return
        }
        findPreference<CheckBoxPreference>(key)?.apply {
            isEnabled = false
            setSummary(R.string.perf_overlay_not_available)
        }
    }
}
