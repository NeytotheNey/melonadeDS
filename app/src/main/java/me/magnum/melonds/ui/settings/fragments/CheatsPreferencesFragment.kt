package me.magnum.melonds.ui.settings.fragments

import android.Manifest
import android.os.Build
import android.os.Bundle
import android.view.View
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.fragment.app.viewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.preference.Preference
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.FilePickerContract
import me.magnum.melonds.extensions.isNotificationPermissionGranted
import me.magnum.melonds.ui.settings.CheatsImportProgressDialog
import me.magnum.melonds.ui.settings.PreferenceFragmentTitleProvider
import me.magnum.melonds.ui.settings.viewmodel.CheatsPreferencesViewModel

@AndroidEntryPoint
class CheatsPreferencesFragment : BasePreferenceFragment(), PreferenceFragmentTitleProvider {

    private val viewModel by viewModels<CheatsPreferencesViewModel>()

    private val cheatFilePickerLauncher = registerForActivityResult(FilePickerContract(Permission.READ)) {
        if (it != null) {
            viewModel.importCheatsDatabase(it)
            CheatsImportProgressDialog().show(childFragmentManager, null)
        }
    }

    private val notificationPermissionLauncher = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        handleCheatsImport()
    }

    override fun getTitle() = getString(R.string.cheats)

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.pref_cheats, rootKey)
        val importCheatsPreference = findPreference<Preference>("cheats_import")!!
        val deleteImportedCheatsPreference = findPreference<Preference>("cheats_delete_imported")!!

        importCheatsPreference.setOnPreferenceClickListener {
            if (!requestNotificationPermission()) {
                handleCheatsImport()
            }
            true
        }
        deleteImportedCheatsPreference.setOnPreferenceClickListener {
            unlessImporting { showDeleteImportedCheatsDialog() }
            true
        }
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.STARTED) {
                viewModel.importedCheatsDeletedEvent.collect { result ->
                    val message = result.fold(
                        onSuccess = { if (it > 0) R.string.imported_cheats_deleted else R.string.no_imported_cheats },
                        onFailure = { R.string.delete_imported_cheats_failed },
                    )
                    Toast.makeText(requireContext(), message, Toast.LENGTH_SHORT).show()
                }
            }
        }
    }

    private fun showDeleteImportedCheatsDialog() {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.delete_imported_cheats)
            .setMessage(R.string.delete_imported_cheats_confirmation)
            .setPositiveButton(R.string.delete) { _, _ ->
                // An import can have started while the question was open
                unlessImporting { viewModel.deleteImportedCheats() }
            }
            .setNegativeButton(R.string.cancel, null)
            .show()
    }

    private fun handleCheatsImport() {
        unlessImporting { cheatFilePickerLauncher.launch(Pair(null, arrayOf("text/xml", "application/octet-stream"))) }
    }

    /** Runs [action], or shows the progress of an import that is running. */
    private fun unlessImporting(action: () -> Unit) {
        if (viewModel.areCheatsBeingImported()) {
            CheatsImportProgressDialog().show(childFragmentManager, null)
        } else {
            action()
        }
    }

    /** Requests the notification permission if required; returns whether it is being requested. */
    private fun requestNotificationPermission(): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            return false
        }

        return if (requireContext().isNotificationPermissionGranted()) {
            false
        } else {
            notificationPermissionLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
            true
        }
    }
}