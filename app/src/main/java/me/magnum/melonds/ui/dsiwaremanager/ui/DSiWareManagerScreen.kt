package me.magnum.melonds.ui.dsiwaremanager.ui

import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.core.graphics.createBitmap
import androidx.core.graphics.set
import kotlinx.coroutines.flow.collectLatest
import me.magnum.melonds.R
import me.magnum.melonds.common.Permission
import me.magnum.melonds.common.contracts.FilePickerContract
import me.magnum.melonds.domain.model.ConfigurationDirResult
import me.magnum.melonds.domain.model.DSiWareTitle
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.dsinand.DSiWareTitleFileType
import me.magnum.melonds.domain.model.dsinand.ImportDSiWareTitleResult
import me.magnum.melonds.ui.common.TerminalLoading
import me.magnum.melonds.ui.common.TerminalLoadingBox
import me.magnum.melonds.ui.common.TerminalPage
import me.magnum.melonds.ui.common.TerminalPageAction
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalMenu
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalMessage
import me.magnum.melonds.ui.dsiwaremanager.DSiWareManagerViewModel
import me.magnum.melonds.ui.dsiwaremanager.model.DSiWareManagerUiState
import me.magnum.melonds.ui.dsiwaremanager.model.ImportExportDSiWareTitleFileEvent
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.settings.SettingsActivity
import me.magnum.melonds.ui.theme.MelonTheme

@Composable
fun DSiWareManagerScreen(
    viewModel: DSiWareManagerViewModel,
    onBackClick: () -> Unit,
) {
    val state by viewModel.state.collectAsState()
    val importingTitle = viewModel.importingTitle.collectAsState(false)
    val context = LocalContext.current
    val showingRomList = rememberSaveable(null) { mutableStateOf(false) }

    val importTitleFilePickLauncher = rememberDSiWareTitleImportFilePicker(
        onFilePicked = viewModel::importDSiWareTitleFile,
    )
    val exportTitleFilePickLauncher = rememberDSiWareTitleExportFilePicker(
        onFilePicked = viewModel::exportDSiWareTitleFile,
    )

    val importTitleLauncher = rememberLauncherForActivityResult(FilePickerContract(Permission.READ)) {
        if (it != null) {
            viewModel.importTitleToNand(it)
        }
    }

    val currentState = state
    TerminalPage(
        title = stringResource(R.string.dsiware_manager),
        onBack = onBackClick,
        actions = if (currentState is DSiWareManagerUiState.Ready) {
            {
                ImportTitleAction(
                    onImportFromFile = { importTitleLauncher.launch(null to arrayOf("*/*")) },
                    onImportFromRomList = { showingRomList.value = true },
                )
            }
        } else {
            null
        },
    ) { padding ->
        val fill = Modifier.fillMaxSize().padding(padding)
        when (currentState) {
            is DSiWareManagerUiState.DSiSetupInvalid -> InvalidSetup(fill, currentState.status, viewModel::revalidateBiosConfiguration)
            is DSiWareManagerUiState.Loading -> TerminalLoading(fill)
            is DSiWareManagerUiState.Ready -> {
                Ready(
                    contentPadding = padding,
                    titles = currentState.titles,
                    onDeleteTitle = viewModel::deleteTitle,
                    onImportTitleFile = importTitleFilePickLauncher::launch,
                    onExportTitleFile = exportTitleFilePickLauncher::launch,
                    retrieveTitleIcon = viewModel::getTitleIcon,
                )
            }
            is DSiWareManagerUiState.Error -> TerminalMessage(stringResource(R.string.terminal_error), stringResource(R.string.dsiware_manager_load_error), fill)
        }
    }

    if (showingRomList.value) {
        DSiWareRomListDialog(
            onDismiss = { showingRomList.value = false },
            onRomSelected = {
                viewModel.importTitleToNand(it.uri)
                showingRomList.value = false
            },
        )
    }

    if (importingTitle.value) {
        Dialog(
            properties = DialogProperties(dismissOnBackPress = false, dismissOnClickOutside = false),
            onDismissRequest = { },
        ) {
            TerminalLoadingBox()
        }
    }

    LaunchedEffect(null) {
        viewModel.importTitleError.collectLatest {
            Toast.makeText(context, getImportTitleResultMessage(context, it), Toast.LENGTH_LONG).show()
        }
    }

    LaunchedEffect(null) {
        viewModel.importExportFileEvent.collectLatest {
            Toast.makeText(context, getImportExportFileErrorMessage(context, it), Toast.LENGTH_SHORT).show()
        }
    }
}

/** The button that adds a title, with a menu of where from. */
@Composable
internal fun ImportTitleAction(onImportFromFile: () -> Unit, onImportFromRomList: () -> Unit) {
    var isMenuOpen by remember { mutableStateOf(false) }
    Box {
        TerminalPageAction(stringResource(R.string.import_dsiware_title), onClick = { isMenuOpen = true })
        TerminalMenu(
            expanded = isMenuOpen,
            onDismissRequest = { isMenuOpen = false },
            items = listOf(
                TerminalMenuItem(stringResource(R.string.dsiware_import_from_file)) {
                    isMenuOpen = false
                    onImportFromFile()
                },
                TerminalMenuItem(stringResource(R.string.dsiware_import_from_rom_list)) {
                    isMenuOpen = false
                    onImportFromRomList()
                },
            ),
        )
    }
}

@Composable
internal fun InvalidSetup(modifier: Modifier, configurationStatus: ConfigurationDirResult.Status, onBiosConfigurationFinished: () -> Unit) {
    val context = LocalContext.current
    val biosSetupLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        onBiosConfigurationFinished()
    }
    val (message, button) = when (configurationStatus) {
        ConfigurationDirResult.Status.UNSET -> R.string.dsiware_manager_no_dsi_setup to R.string.dsiware_manager_setup
        ConfigurationDirResult.Status.INVALID -> R.string.dsiware_manager_invalid_dsi_setup to R.string.dsiware_manager_fix_setup
        ConfigurationDirResult.Status.VALID -> return
    }
    TerminalMessage(stringResource(R.string.terminal_dsi_setup), stringResource(message), modifier) {
        val focus = rememberPixelFocus()
        TerminalBoxButton(
            text = stringResource(button),
            onClick = {
                val intent = Intent(context, SettingsActivity::class.java).apply {
                    putExtra(SettingsActivity.KEY_ENTRY_POINT, SettingsActivity.CUSTOM_FIRMWARE_ENTRY_POINT)
                }
                biosSetupLauncher.launch(intent)
            },
            modifier = focus.modifier,
            focused = focus.showsRing,
        )
    }
}

@Composable
internal fun Ready(
    contentPadding: PaddingValues,
    titles: List<DSiWareTitle>,
    onDeleteTitle: (DSiWareTitle) -> Unit,
    onImportTitleFile: (DSiWareTitle, DSiWareTitleFileType) -> Unit,
    onExportTitleFile: (DSiWareTitle, DSiWareTitleFileType) -> Unit,
    retrieveTitleIcon: (DSiWareTitle) -> RomIcon,
) {
    if (titles.isEmpty()) {
        TerminalMessage(stringResource(R.string.terminal_no_titles), stringResource(R.string.no_dsiware_titles_installed), Modifier.fillMaxSize().padding(contentPadding))
        return
    }
    LazyColumn(Modifier.fillMaxSize(), contentPadding = contentPadding) {
        items(
            items = titles,
            key = { it.titleId },
        ) { dSiWareTitle ->
            DSiWareItem(
                item = dSiWareTitle,
                onDeleteClicked = { onDeleteTitle(dSiWareTitle) },
                onImportFile = { onImportTitleFile(dSiWareTitle, it) },
                onExportFile = { onExportTitleFile(dSiWareTitle, it) },
                retrieveTitleIcon = { retrieveTitleIcon(dSiWareTitle) },
            )
        }
    }
}

private fun getImportTitleResultMessage(context: Context, result: ImportDSiWareTitleResult): String {
    return when (result) {
        ImportDSiWareTitleResult.SUCCESS -> ""
        ImportDSiWareTitleResult.NAND_NOT_OPEN -> context.getString(R.string.dsiware_manager_import_title_error_open_nand_failed)
        ImportDSiWareTitleResult.ERROR_OPENING_FILE -> context.getString(R.string.dsiware_manager_import_title_error_open_file_failed)
        ImportDSiWareTitleResult.NOT_DSIWARE_TITLE -> context.getString(R.string.dsiware_manager_import_title_error_not_dsiware_title)
        ImportDSiWareTitleResult.TITLE_ALREADY_IMPORTED -> context.getString(R.string.dsiware_manager_import_title_error_title_already_imported)
        ImportDSiWareTitleResult.INSATLL_FAILED -> context.getString(R.string.dsiware_manager_import_title_error_insatll_failed)
        ImportDSiWareTitleResult.METADATA_FETCH_FAILED -> context.getString(R.string.dsiware_manager_import_title_error_metadat_fetch_failed)
        ImportDSiWareTitleResult.UNKNOWN -> context.getString(R.string.dsiware_manager_import_title_error_unknown)
    }
}

private fun getImportExportFileErrorMessage(context: Context, result: ImportExportDSiWareTitleFileEvent): String {
    return when (result) {
        is ImportExportDSiWareTitleFileEvent.ImportSuccess -> context.getString(R.string.dsiware_manager_import_file_success, result.fileName)
        is ImportExportDSiWareTitleFileEvent.ImportError -> context.getString(R.string.dsiware_manager_import_file_error)
        is ImportExportDSiWareTitleFileEvent.ExportSuccess -> context.getString(R.string.dsiware_manager_export_file_success, result.fileName)
        is ImportExportDSiWareTitleFileEvent.ExportError -> context.getString(R.string.dsiware_manager_export_file_error)
    }
}

@Preview(showBackground = true)
@Preview(showBackground = true, uiMode = Configuration.UI_MODE_NIGHT_YES)
@Composable
private fun PreviewDSiWareManagerReady() {
    val bitmap = createBitmap(1, 1).apply { this[0, 0] = 0xFF777777.toInt() }

    MelonTheme {
        Ready(
            contentPadding = PaddingValues(0.dp),
            titles = listOf(
                DSiWareTitle("Legit Game", "Notendo", 0, ByteArray(0), 0, 0, 0),
                DSiWareTitle("Legit Game: Snapped!", "Upasuft", 1, ByteArray(0), 0, 0, 0),
                DSiWareTitle("Highway 4 - Mediocre Racing", "Microware", 2, ByteArray(0), 0, 0, 0),
            ),
            onDeleteTitle = {},
            onImportTitleFile = { _, _ -> },
            onExportTitleFile = { _, _ -> },
            retrieveTitleIcon = { RomIcon(bitmap, RomIconFiltering.NONE) },
        )
    }
}

@Preview(showBackground = true)
@Preview(showBackground = true, uiMode = Configuration.UI_MODE_NIGHT_YES)
@Composable
private fun PreviewDSiWareManagerInvalidSetup() {
    MelonTheme {
        InvalidSetup(
            modifier = Modifier.fillMaxSize(),
            configurationStatus = ConfigurationDirResult.Status.INVALID,
            onBiosConfigurationFinished = {},
        )
    }
}
