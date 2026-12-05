package me.magnum.melonds.ui.settings.fragments

import android.app.ActivityManager
import android.os.Bundle
import androidx.core.content.getSystemService
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.SwitchPreference
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.R
import me.magnum.melonds.common.PreferenceKeys
import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.utils.enumValueOfIgnoreCase

@AndroidEntryPoint
class VideoPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private companion object {
        const val GLES_3_2 = 0x30002
    }

    // Only the OpenGL and compute renderers have an internal resolution, upscaled display capture, 2D smoothing and the sharper rotated 2D
    private lateinit var internalResolutionPreference: Preference
    private lateinit var hiresCapturePreference: Preference
    // Smooth 2D edges and sharper rotated 2D are exclusive, as the lines the shadow draws lose the smoothing: turning one on turns the other off
    private lateinit var filter2dPreference: SwitchPreference
    private lateinit var sharperRotated2dPreference: SwitchPreference
    // The software renderer only does the normal width
    private lateinit var widescreenDefaultPreference: Preference
    private lateinit var edgeMarkingPreference: Preference
    // Only the OpenGL renderer has the floor seams fix
    private lateinit var glSeamsPreference: Preference
    private lateinit var rendererCategory: PreferenceCategory
    private lateinit var enhancementsCategory: PreferenceCategory
    // Only the OpenGL and compute renderers can draw the in-between frames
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

        val rendererPreference = findPreference<ListPreference>("video_renderer")!!

        val activityManager = requireContext().getSystemService<ActivityManager>()

        rendererPreference.apply {
            val deviceGlesVersion = activityManager?.deviceConfigurationInfo?.reqGlEsVersion ?: 0
            if (deviceGlesVersion >= GLES_3_2) {
                // Compute runs on any GLES 3.2 GPU. It used to be Qualcomm-only, until the Mali
                // uvec4 atomic workaround (core 4b58305d) fixed the missing blocks on Mali
                setOnPreferenceChangeListener { _, newValue ->
                    onRendererPreferenceChanged(newValue as String)
                    true
                }
            } else {
                // GLES 3.2 is not supported. Remove the preference
                isVisible = false
            }
        }

        onRendererPreferenceChanged(rendererPreference.value)
    }

    private fun onRendererPreferenceChanged(rendererValue: String) {
        val newRenderer = enumValueOfIgnoreCase<VideoRenderer>(rendererValue)
        val isSoftwareRenderer = newRenderer == VideoRenderer.SOFTWARE
        internalResolutionPreference.isVisible = !isSoftwareRenderer
        hiresCapturePreference.isVisible = !isSoftwareRenderer
        filter2dPreference.isVisible = !isSoftwareRenderer
        sharperRotated2dPreference.isVisible = !isSoftwareRenderer
        widescreenDefaultPreference.isVisible = !isSoftwareRenderer
        edgeMarkingPreference.isVisible = !isSoftwareRenderer
        glSeamsPreference.isEnabled = newRenderer == VideoRenderer.OPENGL
        smooth30FpsPreference.isEnabled = !isSoftwareRenderer
        // The renderer option is hidden on devices without GLES 3.2, which can leave the section empty, and every enhancement is hidden for
        // software
        updateGroupVisibility(rendererCategory)
        updateGroupVisibility(enhancementsCategory)
    }

    override fun getTitle(): String {
        return getString(R.string.settings_display)
    }
}