package me.magnum.melonds.ui.dsiwaremanager.ui

import android.content.res.Configuration.UI_MODE_NIGHT_YES
import android.net.Uri
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.adaptive.currentWindowAdaptiveInfoV2
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Devices
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.core.graphics.createBitmap
import androidx.core.graphics.set
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.window.core.layout.WindowSizeClass
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.ui.common.FullScreen
import me.magnum.melonds.ui.common.PickerRomRow
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.component.dialog.BaseDialog
import me.magnum.melonds.ui.common.component.dialog.DialogButton
import me.magnum.melonds.ui.common.terminal.TerminalMessage
import me.magnum.melonds.ui.dsiwaremanager.DSiWareRomListViewModel
import me.magnum.melonds.ui.dsiwaremanager.model.DSiWareMangerRomListUiState
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.theme.MelonTheme

@Composable
fun DSiWareRomListDialog(
    romListViewModel: DSiWareRomListViewModel = viewModel(),
    onDismiss: () -> Unit,
    onRomSelected: (Rom) -> Unit,
) {
    val romsUiState by romListViewModel.dsiWareRoms.collectAsState()

    DSiWareRomListDialogImpl(
        romsUiState = romsUiState,
        onDismiss = onDismiss,
        onRomSelected = onRomSelected,
        retrieveRomIcon = { romListViewModel.getRomIcon(it) },
    )
}

@Composable
private fun DSiWareRomListDialogImpl(
    romsUiState: DSiWareMangerRomListUiState,
    onDismiss: () -> Unit,
    onRomSelected: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
) {
    val windowSizeClass = currentWindowAdaptiveInfoV2().windowSizeClass
    val isLargeScreen = windowSizeClass.isWidthAtLeastBreakpoint(WindowSizeClass.WIDTH_DP_EXPANDED_LOWER_BOUND)
    if (isLargeScreen) {
        PopupDialog(
            romsUiState = romsUiState,
            onDismiss = onDismiss,
            onRomSelected = onRomSelected,
            retrieveRomIcon = retrieveRomIcon,
        )
    } else {
        FullScreenDialog(
            romsUiState = romsUiState,
            onDismiss = onDismiss,
            onRomSelected = onRomSelected,
            retrieveRomIcon = retrieveRomIcon,
        )
    }
}

@Composable
private fun FullScreenDialog(
    romsUiState: DSiWareMangerRomListUiState,
    onDismiss: () -> Unit,
    onRomSelected: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon
) {
    FullScreen(onDismiss = onDismiss) {
        TerminalPage(stringResource(R.string.select_dsiware_title), onBack = onDismiss) { padding ->
            RomListContent(romsUiState, Modifier.fillMaxSize(), padding, onRomSelected, retrieveRomIcon)
        }
    }
}

@Composable
private fun PopupDialog(
    romsUiState: DSiWareMangerRomListUiState,
    onDismiss: () -> Unit,
    onRomSelected: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon
) {
    BaseDialog(
        onDismiss = onDismiss,
        title = stringResource(id = R.string.select_dsiware_title),
        allowContentScroll = false,
        content = {
            RomListContent(romsUiState, Modifier.fillMaxWidth(), PaddingValues(horizontal = 24.dp), onRomSelected, retrieveRomIcon)
        },
        buttons = {
            DialogButton(
                text = stringResource(R.string.cancel),
                onClick = onDismiss,
            )
        },
    )
}

@Composable
internal fun RomListContent(
    romsUiState: DSiWareMangerRomListUiState,
    modifier: Modifier,
    contentPadding: PaddingValues,
    onRomSelected: (Rom) -> Unit,
    retrieveRomIcon: suspend (Rom) -> RomIcon,
) {
    when (romsUiState) {
        is DSiWareMangerRomListUiState.Loading -> TerminalLoading(modifier.padding(contentPadding))
        is DSiWareMangerRomListUiState.Loaded -> {
            LazyColumn(modifier, contentPadding = contentPadding) {
                items(romsUiState.roms) {
                    PickerRomRow(it, onClick = { onRomSelected(it) }, retrieveRomIcon)
                }
            }
        }
        is DSiWareMangerRomListUiState.Empty -> {
            TerminalMessage(stringResource(R.string.terminal_no_roms), stringResource(R.string.no_dsiware_roms_found), modifier.padding(contentPadding))
        }
    }
}

@Composable
@Preview
@Preview(uiMode = UI_MODE_NIGHT_YES)
@Preview(device = Devices.PIXEL_TABLET)
@Preview(device = Devices.PIXEL_TABLET, uiMode = UI_MODE_NIGHT_YES)
private fun PreviewDSiWareRomListDialog() {
    val bitmap = createBitmap(1, 1).apply { this[0, 0] = 0xFF777777.toInt() }

    MelonTheme {
        DSiWareRomListDialogImpl(
            romsUiState = DSiWareMangerRomListUiState.Loaded(
                listOf(
                    Rom("Legit Game", "Gamewicked", "legit_game.nds", Uri.EMPTY, Uri.EMPTY, RomConfig(), null, true, ""),
                    Rom("Legit Game: Snapped!", "Nontendo", "legit_game_snapped.nds", Uri.EMPTY, Uri.EMPTY, RomConfig(), null, true, ""),
                    Rom("Highway 4 - Mediocre Racing", "Someware", "highway_4_mediocre_racing.nds", Uri.EMPTY, Uri.EMPTY, RomConfig(), null, true, ""),
                )
            ),
            onDismiss = {},
            onRomSelected = {},
            retrieveRomIcon = { RomIcon(bitmap, RomIconFiltering.NONE) },
        )
    }
}

@Composable
@Preview
@Preview(uiMode = UI_MODE_NIGHT_YES)
@Preview(device = Devices.PIXEL_TABLET)
@Preview(device = Devices.PIXEL_TABLET, uiMode = UI_MODE_NIGHT_YES)
private fun PreviewDSiWareRomListDialogEmpty() {
    MelonTheme {
        DSiWareRomListDialogImpl(
            romsUiState = DSiWareMangerRomListUiState.Empty,
            onDismiss = {},
            onRomSelected = {},
            retrieveRomIcon = { RomIcon(null, RomIconFiltering.NONE) },
        )
    }
}
