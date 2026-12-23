package me.magnum.melonds.ui.settings.fragments

import android.app.ActivityManager
import android.os.Bundle
import android.view.View
import androidx.core.content.getSystemService
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.SwitchPreference
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.utils.VulkanSupport
import me.magnum.melonds.utils.enumValueOfIgnoreCaseOrNull

@AndroidEntryPoint
class VideoPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private companion object {
        const val GLES_3_2 = 0x30002
    }

    private lateinit var rendererPreference: ListPreference
    // Only the GPU renderers have an internal resolution, upscaled display capture, 2D smoothing and the sharper rotated 2D
    private lateinit var internalResolutionPreference: Preference
    private lateinit var hiresCapturePreference: Preference
    // Smooth 2D edges and sharper rotated 2D are exclusive, as the shadow's lines lose the smoothing; turning one on turns off the other
    private lateinit var filter2dPreference: SwitchPreference
    private lateinit var sharperRotated2dPreference: SwitchPreference
    // The software renderer only does the normal width
    private lateinit var widescreenDefaultPreference: Preference
    private lateinit var edgeMarkingPreference: Preference
    // Only the OpenGL and Vulkan renderers have the floor seams fix
    private lateinit var glSeamsPreference: Preference
    private lateinit var rendererCategory: PreferenceCategory
    private lateinit var enhancementsCategory: PreferenceCategory
    // Only the GPU renderers can draw the in-between frames
    private lateinit var smooth30FpsPreference: Preference

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_video, rootKey)
        rendererCategory = findPreference(PreferenceKeys.CATEGORY_DISPLAY_3D_RENDERING)!!
        enhancementsCategory = findPreference(PreferenceKeys.CATEGORY_DISPLAY_ENHANCEMENTS)!!

        internalResolutionPreference = findPreference("video_internal_resolution")!!
        hiresCapturePreference = findPreference(PreferenceKeys.VIDEO_HIRES_CAPTURE)!!
        filter2dPreference = findPreference(PreferenceKeys.VIDEO_FILTER_2D)!!
        sharperRotated2dPreference = findPreference(PreferenceKeys.VIDEO_SHARPER_ROTATED_2D)!!
        widescreenDefaultPreference = findPreference(PreferenceKeys.WIDESCREEN_DEFAULT)!!
        edgeMarkingPreference = findPreference(PreferenceKeys.VIDEO_EDGE_MARKING)!!
        glSeamsPreference = findPreference(PreferenceKeys.VIDEO_GL_SEAMS)!!
        filter2dPreference.setOnPreferenceChangeListener { _, newValue ->
            if (newValue == true)
                sharperRotated2dPreference.isChecked = false
            true
        }
        sharperRotated2dPreference.setOnPreferenceChangeListener { _, newValue ->
            if (newValue == true)
                filter2dPreference.isChecked = false
            true
        }
        smooth30FpsPreference = findPreference(PreferenceKeys.FRAME_PACING_SMOOTH_30FPS)!!

        rendererPreference = findPreference("video_renderer")!!

        val activityManager = requireContext().getSystemService<ActivityManager>()

        rendererPreference.apply {
            val deviceGlesVersion = activityManager?.deviceConfigurationInfo?.reqGlEsVersion ?: 0
            if (deviceGlesVersion >= GLES_3_2) {
                setOnPreferenceChangeListener { _, newValue ->
                    onRendererPreferenceChanged(newValue as String)
                    showRenderers(newValue)
                    true
                }
            } else {
                // The device has no GLES 3.2, so the setting is hidden
                isVisible = false
            }
        }

        onRendererPreferenceChanged(rendererPreference.value)
        showRenderers(rendererPreference.value)
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        viewLifecycleOwner.lifecycleScope.launch {
            VulkanSupport.check()
            showRenderers(rendererPreference.value)
            // A longer list alone doesn't draw the row again, and its next arrow depends on it
            refreshRows()
        }
    }

    // Vulkan is only offered where it can run, but a stored one stays in the list, where the row says that games use OpenGL
    private fun showRenderers(selectedValue: String) {
        val vulkanValue = VideoRenderer.VULKAN.name.lowercase()
        val isVulkanSelected = selectedValue == vulkanValue
        val values = resources.getStringArray(R.array.video_renderer_values)
        val shown = values.indices.filter { values[it] != vulkanValue || isVulkanSelected || VulkanSupport.isSupported == true }
        val options = resources.getStringArray(R.array.video_renderer_options)
        rendererPreference.entries = shown.map { options[it] }.toTypedArray()
        rendererPreference.entryValues = shown.map { values[it] }.toTypedArray()
        val isUnavailable = isVulkanSelected && VulkanSupport.isSupported == false
        rendererPreference.summary = if (isUnavailable) getString(R.string.renderer_vulkan_unavailable) else "%s"
    }

    private fun onRendererPreferenceChanged(rendererValue: String) {
        // A name only a newer version knows runs as software, like in a game
        val newRenderer = enumValueOfIgnoreCaseOrNull<VideoRenderer>(rendererValue) ?: VideoRenderer.SOFTWARE
        val isSoftwareRenderer = newRenderer == VideoRenderer.SOFTWARE
        internalResolutionPreference.isVisible = !isSoftwareRenderer
        hiresCapturePreference.isVisible = !isSoftwareRenderer
        filter2dPreference.isVisible = !isSoftwareRenderer
        sharperRotated2dPreference.isVisible = !isSoftwareRenderer
        widescreenDefaultPreference.isVisible = !isSoftwareRenderer
        edgeMarkingPreference.isVisible = !isSoftwareRenderer
        glSeamsPreference.isEnabled = newRenderer == VideoRenderer.OPENGL || newRenderer == VideoRenderer.VULKAN
        smooth30FpsPreference.isEnabled = !isSoftwareRenderer
        // The renderer option and all enhancements can be hidden, which can leave the section empty
        updateGroupVisibility(rendererCategory)
        updateGroupVisibility(enhancementsCategory)
    }

    override fun getTitle(): String {
        return getString(R.string.settings_display)
    }
}