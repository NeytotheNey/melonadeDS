package me.magnum.melonds.ui.inputsetup.ui

import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ControllerConfiguration
import me.magnum.melonds.domain.model.ControllerProfile
import me.magnum.melonds.ui.common.MelonPreviewSet
import me.magnum.melonds.ui.common.TerminalMenuRow
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.component.dialog.TextInputDialog
import me.magnum.melonds.ui.common.component.dialog.TextInputDialogState
import me.magnum.melonds.ui.common.component.dialog.rememberTextInputDialogState
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.inputsetup.ControllerProfilesViewModel
import me.magnum.melonds.ui.theme.MelonTheme
import java.util.UUID

/** The key mapping profiles; the default mapping has no ID. */
@Composable
fun ControllerProfilesScreen(
    viewModel: ControllerProfilesViewModel,
    isPicker: Boolean,
    selectedProfileId: UUID?,
    onProfilePicked: (UUID?) -> Unit,
    onEditProfile: (UUID?) -> Unit,
    onBackClick: () -> Unit,
) {
    val profiles by viewModel.profiles.collectAsStateWithLifecycle()
    val nameDialogState = rememberTextInputDialogState()
    val newProfileName = stringResource(R.string.key_mapping_new_profile)

    ControllerProfilesScreenContent(
        profiles = profiles,
        isPicker = isPicker,
        selectedProfileId = selectedProfileId,
        onProfilePicked = onProfilePicked,
        onEditProfile = onEditProfile,
        onCreateProfile = { nameDialogState.askName(newProfileName) { onEditProfile(viewModel.createProfile(it)) } },
        onRenameProfile = { profile -> nameDialogState.askName(profile.name) { viewModel.renameProfile(profile, it) } },
        onDuplicateProfile = { profile -> nameDialogState.askName(profile.name) { viewModel.duplicateProfile(profile, it) } },
        onDeleteProfile = viewModel::deleteProfile,
        onUndoDelete = viewModel::undoDelete,
        onBackClick = onBackClick,
    )

    TextInputDialog(
        title = stringResource(R.string.key_mapping_profile_name),
        dialogState = nameDialogState,
        textValidator = { it.isNotBlank() },
    )
}

private fun TextInputDialogState.askName(initialName: String, onConfirm: (String) -> Unit) {
    show(
        initialText = initialName,
        onConfirm = onConfirm,
        keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Done),
        highlightInitialText = true,
        singleLine = true,
    )
}

@Composable
private fun ControllerProfilesScreenContent(
    profiles: List<ControllerProfile>,
    isPicker: Boolean,
    selectedProfileId: UUID?,
    onProfilePicked: (UUID?) -> Unit,
    onEditProfile: (UUID?) -> Unit,
    onCreateProfile: () -> Unit,
    onRenameProfile: (ControllerProfile) -> Unit,
    onDuplicateProfile: (ControllerProfile) -> Unit,
    onDeleteProfile: (ControllerProfile) -> Unit,
    onUndoDelete: (ControllerProfile, Int) -> Unit,
    onBackClick: () -> Unit,
) {
    val snackbarHostState = remember { SnackbarHostState() }
    val initialFocusRequester = remember { FocusRequester() }
    val deleteProfileEvent = remember {
        MutableSharedFlow<IndexedValue<ControllerProfile>>(extraBufferCapacity = 10, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    }
    val onProfileClick = if (isPicker) onProfilePicked else onEditProfile
    val editLabel = stringResource(R.string.edit)

    LaunchedEffect(Unit) {
        initialFocusRequester.requestFocus()
    }

    TerminalPage(
        title = stringResource(R.string.key_mapping),
        onBack = onBackClick,
        snackbarHostState = snackbarHostState,
        actions = { TerminalPageAction(stringResource(R.string.key_mapping_new_profile), onCreateProfile) },
    ) { padding ->
        LazyColumn(
            modifier = Modifier.fillMaxSize().focusRequester(initialFocusRequester),
            contentPadding = padding,
        ) {
            item(key = "default") {
                ProfileRow(
                    name = stringResource(R.string.key_mapping_default),
                    onClick = { onProfileClick(null) },
                    // A game whose profile was deleted plays with the default mapping
                    isSelected = if (isPicker) profiles.none { it.id == selectedProfileId } else null,
                    menu = if (isPicker) listOf(TerminalMenuItem(editLabel) { onEditProfile(null) }) else emptyList(),
                )
            }
            itemsIndexed(profiles, key = { _, profile -> profile.id }) { index, profile ->
                val edit = TerminalMenuItem(editLabel) { onEditProfile(profile.id) }
                ProfileRow(
                    name = profile.name,
                    onClick = { onProfileClick(profile.id) },
                    isSelected = if (isPicker) profile.id == selectedProfileId else null,
                    menu = listOfNotNull(
                        edit.takeIf { isPicker },
                        TerminalMenuItem(stringResource(R.string.rename)) { onRenameProfile(profile) },
                        TerminalMenuItem(stringResource(R.string.duplicate)) { onDuplicateProfile(profile) },
                        TerminalMenuItem(stringResource(R.string.delete)) {
                            deleteProfileEvent.tryEmit(IndexedValue(index, profile))
                            onDeleteProfile(profile)
                        },
                    ),
                )
            }
        }
    }

    val resources = LocalResources.current
    LaunchedEffect(deleteProfileEvent) {
        deleteProfileEvent.collect { (index, profile) ->
            val result = snackbarHostState.showSnackbar(
                message = resources.getString(R.string.named_profile_deleted, profile.name),
                actionLabel = resources.getString(R.string.undo),
                duration = SnackbarDuration.Short,
            )
            if (result == SnackbarResult.ActionPerformed) {
                onUndoDelete(profile, index)
            }
        }
    }
}

/** [isSelected] is null where nothing is picked and a tap opens the profile. */
@Composable
private fun ProfileRow(name: String, onClick: () -> Unit, isSelected: Boolean?, menu: List<TerminalMenuItem>) {
    TerminalMenuRow(
        title = name,
        onClick = onClick,
        menu = menu,
        end = isSelected?.let { TerminalRowEnd.Check(it) } ?: TerminalRowEnd.Arrow,
        titleLines = 2,
    )
}

@MelonPreviewSet
@Composable
private fun PreviewControllerProfilesScreen() {
    val profiles = listOf("Racing", "Left-handed").map { ControllerProfile(UUID.randomUUID(), it, ControllerConfiguration(emptyList())) }
    MelonTheme {
        ControllerProfilesScreenContent(
            profiles = profiles,
            isPicker = true,
            selectedProfileId = profiles.first().id,
            onProfilePicked = { },
            onEditProfile = { },
            onCreateProfile = { },
            onRenameProfile = { },
            onDuplicateProfile = { },
            onDeleteProfile = { },
            onUndoDelete = { _, _ -> },
            onBackClick = { },
        )
    }
}
