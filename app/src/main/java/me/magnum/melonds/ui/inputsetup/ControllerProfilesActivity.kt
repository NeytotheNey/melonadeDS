package me.magnum.melonds.ui.inputsetup

import android.content.Intent
import android.os.Bundle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.appcompat.app.AppCompatActivity
import dagger.hilt.android.AndroidEntryPoint
import me.magnum.melonds.ui.inputsetup.ui.ControllerProfilesScreen
import me.magnum.melonds.ui.theme.MelonTheme
import java.util.UUID

@AndroidEntryPoint
class ControllerProfilesActivity : AppCompatActivity() {
    companion object {
        // Whether a tap picks a game's profile instead of opening it
        const val KEY_IS_PICKER = "is_picker"
        // The picked profile's ID, here and in the result; missing means the default mapping
        const val KEY_SELECTED_PROFILE_ID = "selected_profile_id"
    }

    private val viewModel: ControllerProfilesViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        val isPicker = intent.getBooleanExtra(KEY_IS_PICKER, false)
        val selectedProfileId = intent.getStringExtra(KEY_SELECTED_PROFILE_ID)?.let { UUID.fromString(it) }
        setContent {
            MelonTheme {
                ControllerProfilesScreen(
                    viewModel = viewModel,
                    isPicker = isPicker,
                    selectedProfileId = selectedProfileId,
                    onProfilePicked = ::returnProfile,
                    onEditProfile = ::editProfile,
                    onBackClick = ::finish,
                )
            }
        }
    }

    // Only a tap gives a result, so a game keeps the ID of a profile deleted here and gets it back with an undo
    private fun returnProfile(profileId: UUID?) {
        setResult(RESULT_OK, Intent().putExtra(KEY_SELECTED_PROFILE_ID, profileId?.toString()))
        finish()
    }

    private fun editProfile(profileId: UUID?) {
        startActivity(Intent(this, InputSetupActivity::class.java).putExtra(InputSetupActivity.KEY_PROFILE_ID, profileId?.toString()))
    }
}
