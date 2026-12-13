package me.magnum.melonds.ui.settings.fragments

import android.content.SharedPreferences
import android.os.Bundle
import androidx.lifecycle.lifecycleScope
import androidx.preference.CheckBoxPreference
import androidx.preference.ListPreference
import androidx.preference.Preference
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.PerformanceMonitor
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.PerformanceOverlaySources
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.preferences.PerformanceOverlayPreviewPreference
import me.magnum.melonds.ui.settings.preferences.SliderPreference
import javax.inject.Inject

@AndroidEntryPoint
class PerformanceOverlayPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    @Inject lateinit var settingsRepository: SettingsRepository

    private var unavailableMonitors: Set<PerformanceMonitor> = emptySet()
    // A field, as the preferences only keep a weak reference to their listeners
    private val previewUpdater = SharedPreferences.OnSharedPreferenceChangeListener { _, _ -> updatePreview() }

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

    override fun onResume() {
        super.onResume()
        preferenceManager.sharedPreferences?.registerOnSharedPreferenceChangeListener(previewUpdater)
        updatePreview()
    }

    override fun onPause() {
        preferenceManager.sharedPreferences?.unregisterOnSharedPreferenceChangeListener(previewUpdater)
        super.onPause()
    }

    private fun updatePreview() {
        findPreference<PerformanceOverlayPreviewPreference>("perf_overlay_preview")?.show(settingsRepository.getPerformanceOverlaySettings(), unavailableMonitors)
    }

    private fun showAvailability(availability: PerformanceOverlaySources.Availability) {
        unavailableMonitors = buildSet {
            if (!availability.isCpuAvailable) add(PerformanceMonitor.CPU)
            if (!availability.isGpuAvailable) add(PerformanceMonitor.GPU)
            if (!availability.isRamAvailable) add(PerformanceMonitor.RAM)
            if (availability.temperatureSource == null) add(PerformanceMonitor.TEMPERATURE)
        }
        updatePreview()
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
