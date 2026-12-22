package me.magnum.melonds.ui.settings.fragments

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.core.content.edit
import androidx.fragment.app.Fragment
import androidx.preference.PreferenceManager
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.SettingsPageRow
import me.magnum.melonds.ui.settings.settingsContentPadding
import me.magnum.melonds.ui.settings.settingsPageView

class SoftInputBehaviourPreferencesFragment : Fragment(), PreferenceFragmentTitleProvider {

    override fun getTitle() = getString(R.string.soft_input_behaviour)

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        return settingsPageView { SoftInputBehaviourPreferencesScreen() }
    }
}

@Composable
private fun SoftInputBehaviourPreferencesScreen() {
    val context = LocalContext.current
    val resources = LocalResources.current
    val behaviourValues = remember {
        resources.getStringArray(R.array.soft_input_behaviour)
    }
    val behaviourOptions = remember {
        resources.getStringArray(R.array.soft_input_behaviour_options)
    }
    val behaviourDescriptions = remember {
        resources.getStringArray(R.array.soft_input_behaviour_descriptions)
    }
    val sharedPreferences = remember {
        PreferenceManager.getDefaultSharedPreferences(context)
    }
    var softInputBehaviour by remember(sharedPreferences) {
        val initialPreference = sharedPreferences.getString("soft_input_behaviour", "hide_system_buttons_when_controller_connected")
        // An unknown value falls back to the default, like in SharedPreferencesSettingsRepository
        val initialBehaviour = SoftInputBehaviour.entries.getOrElse(behaviourValues.indexOf(initialPreference)) {
            SoftInputBehaviour.HIDE_SYSTEM_BUTTONS_WHEN_CONTROLLERS_CONNECTED
        }
        mutableStateOf(initialBehaviour)
    }

    Column(
        modifier = Modifier.fillMaxSize()
            .verticalScroll(rememberScrollState())
            .selectableGroup()
            .padding(settingsContentPadding()),
    ) {
        SoftInputBehaviour.entries.forEachIndexed { index, behaviour ->
            SettingsPageRow(
                title = behaviourOptions[index],
                summary = behaviourDescriptions[index],
                selected = softInputBehaviour == behaviour,
                onClick = {
                    softInputBehaviour = behaviour
                    sharedPreferences.edit {
                        putString("soft_input_behaviour", behaviourValues[index])
                    }
                },
            )
        }
    }
}

@MelonPreviewSet
@Composable
private fun PreviewSoftInputBehaviourPreferencesScreen() {
    TerminalTheme(isSystemInDarkTheme()) {
        SoftInputBehaviourPreferencesScreen()
    }
}