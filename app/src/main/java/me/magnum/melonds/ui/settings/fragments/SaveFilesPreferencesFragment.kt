package me.magnum.melonds.ui.settings.fragments

import android.app.ActivityManager
import android.os.Bundle
import androidx.core.content.edit
import androidx.core.content.getSystemService
import androidx.preference.Preference
import androidx.preference.SeekBarPreference
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.common.DirectoryAccessValidator
import me.magnum.melonds.common.defaultRewindWindowSteps
import me.magnum.melonds.common.UriPermissionManager
import me.magnum.melonds.domain.model.SizeUnit
import me.magnum.melonds.ui.settings.PreferenceFragmentHelper
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.utils.SizeUtils
import javax.inject.Inject

@AndroidEntryPoint
class SaveFilesPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private val helper by lazy { PreferenceFragmentHelper(this, uriPermissionManager, directoryAccessValidator) }
    @Inject lateinit var uriPermissionManager: UriPermissionManager
    @Inject lateinit var directoryAccessValidator: DirectoryAccessValidator

    override fun getTitle() = getString(R.string.settings_saves_and_rewind)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        // The default rewind length depends on the device's memory, so the XML cannot hold it. A slider stores its
        // XML default when it is inflated, so the value must be stored before that.
        preferenceManager.sharedPreferences?.let {
            if (!it.contains("rewind_window")) {
                it.edit { putInt("rewind_window", defaultRewindWindowSteps(requireContext())) }
            }
        }
        setPreferencesFromResource(R.xml.pref_save_files, rootKey)
        helper.setupStoragePickerPreference(findPreference("sram_dir")!!)
        setupRewindPreferences()
    }

    private fun setupRewindPreferences() {
        val rewindPeriodPreference = findPreference<SeekBarPreference>("rewind_period")!!
        val rewindWindowPreference = findPreference<SeekBarPreference>("rewind_window")!!
        val rewindInfoPreference = findPreference<Preference>("rewind_info")!!

        val deviceMemory = requireContext().getSystemService<ActivityManager>()?.let {
            val memoryInfo = ActivityManager.MemoryInfo()
            it.getMemoryInfo(memoryInfo)
            SizeUnit.Bytes(memoryInfo.totalMem)
        }

        rewindPeriodPreference.setOnPreferenceChangeListener { _, newValue ->
            updateRewindInfo(rewindInfoPreference, newValue as Int, rewindWindowPreference.value, deviceMemory)
            true
        }
        rewindWindowPreference.setOnPreferenceChangeListener { _, newValue ->
            updateRewindInfo(rewindInfoPreference, rewindPeriodPreference.value, newValue as Int, deviceMemory)
            true
        }

        setSliderSummary(rewindPeriodPreference) { getString(R.string.rewind_time_seconds, it.toString()) }
        // The window is set in steps of 10 seconds
        setSliderSummary(rewindWindowPreference) { getString(R.string.rewind_time_seconds, (it * 10).toString()) }
        updateRewindInfo(rewindInfoPreference, rewindPeriodPreference.value, rewindWindowPreference.value, deviceMemory)
    }

    private fun updateRewindInfo(rewindInfoPreference: Preference, rewindPeriodValue: Int, rewindWindowValue: Int, deviceMemory: SizeUnit?) {
        val rewindPeriod = rewindPeriodValue
        val rewindWindow = rewindWindowValue * 10
        val recommendedMaximumMemoryUsage = deviceMemory?.let { it * 0.2f }

        val maximumRewindStates = rewindWindow / rewindPeriod
        // A DS-mode state is about 7.2 MB (White 2). A DSi-mode state holds 16 MB of main RAM, about 20 MB.
        val maximumMemoryUsage = SizeUnit.MB(8) * maximumRewindStates
        val memoryUsageRepresentation = SizeUtils.getBestSizeStringRepresentation(requireContext(), maximumMemoryUsage, 2)

        val summaryStringBuilder = StringBuilder()
        summaryStringBuilder.append(getString(R.string.rewind_max_memory_usage, memoryUsageRepresentation))

        if (recommendedMaximumMemoryUsage != null && maximumMemoryUsage > recommendedMaximumMemoryUsage) {
            summaryStringBuilder.appendLine()
            summaryStringBuilder.append(getString(R.string.rewind_memory_usage_above_recommended_limit))
        }

        rewindInfoPreference.summary = summaryStringBuilder.toString()
    }
}
