package me.magnum.melonds.ui.dsiwaremanager.ui

import android.content.res.Configuration.UI_MODE_NIGHT_YES
import androidx.compose.foundation.layout.Box
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.tooling.preview.Preview
import androidx.core.graphics.createBitmap
import androidx.core.graphics.set
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.DSiWareTitle
import me.magnum.melonds.domain.model.RomIconFiltering
import me.magnum.melonds.domain.model.dsinand.DSiWareTitleFileType
import me.magnum.melonds.ui.common.PageRowIcon
import me.magnum.melonds.ui.common.TerminalPageRow
import me.magnum.melonds.ui.common.terminal.TERMINAL_OPTIONS
import me.magnum.melonds.ui.common.terminal.TerminalMenu
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.dsiwaremanager.model.DSiWareItemDropdownMenu
import me.magnum.melonds.ui.romlist.RomIcon
import me.magnum.melonds.ui.theme.MelonTheme

/** An installed title; the row and the Menu key open its options. */
@Composable
fun DSiWareItem(
    item: DSiWareTitle,
    onDeleteClicked: () -> Unit,
    onImportFile: (DSiWareTitleFileType) -> Unit,
    onExportFile: (DSiWareTitleFileType) -> Unit,
    retrieveTitleIcon: () -> RomIcon,
) {
    var dropdownMenu by remember(item) { mutableStateOf(DSiWareItemDropdownMenu.NONE) }
    val icon = remember(item.titleId) { retrieveTitleIcon() }
    val options = stringResource(R.string.options)

    TerminalPageRow(
        title = item.name,
        onClick = { dropdownMenu = DSiWareItemDropdownMenu.MAIN },
        modifier = Modifier.onKeyEvent {
            val opens = it.type == KeyEventType.KeyDown && it.key == Key.Menu
            if (opens) dropdownMenu = DSiWareItemDropdownMenu.MAIN
            opens
        },
        summary = item.producer,
        end = TerminalRowEnd.Custom { ink, _ ->
            Box {
                TerminalText(TERMINAL_OPTIONS, Modifier.clearAndSetSemantics { contentDescription = options }, TerminalTheme.typography.mono16, ink)
                ItemMenu(
                    item = item,
                    menu = dropdownMenu,
                    onOpenMenu = { dropdownMenu = it },
                    onDeleteItem = onDeleteClicked,
                    onImportFile = onImportFile,
                    onExportFile = onExportFile,
                )
            }
        },
        leading = { PageRowIcon(icon) },
    )
}

@Composable
private fun ItemMenu(
    item: DSiWareTitle,
    menu: DSiWareItemDropdownMenu,
    onOpenMenu: (DSiWareItemDropdownMenu) -> Unit,
    onDeleteItem: () -> Unit,
    onImportFile: (DSiWareTitleFileType) -> Unit,
    onExportFile: (DSiWareTitleFileType) -> Unit,
) {
    val items = when (menu) {
        DSiWareItemDropdownMenu.NONE -> return
        DSiWareItemDropdownMenu.MAIN -> listOf(
            TerminalMenuItem(stringResource(R.string.dsiware_manager_import_data)) { onOpenMenu(DSiWareItemDropdownMenu.IMPORT) },
            TerminalMenuItem(stringResource(R.string.dsiware_manager_export_data)) { onOpenMenu(DSiWareItemDropdownMenu.EXPORT) },
            TerminalMenuItem(stringResource(R.string.delete)) {
                onOpenMenu(DSiWareItemDropdownMenu.NONE)
                onDeleteItem()
            },
        )
        DSiWareItemDropdownMenu.IMPORT -> item.saveFileItems(onOpenMenu, onImportFile)
        DSiWareItemDropdownMenu.EXPORT -> item.saveFileItems(onOpenMenu, onExportFile)
    }
    // A menu of its own for each step, so its first line gets the focus
    key(menu) {
        TerminalMenu(expanded = true, onDismissRequest = { onOpenMenu(DSiWareItemDropdownMenu.NONE) }, items = items)
    }
}

/** A line for each kind of save file, which can only be picked when the title has one. */
private fun DSiWareTitle.saveFileItems(onOpenMenu: (DSiWareItemDropdownMenu) -> Unit, onPick: (DSiWareTitleFileType) -> Unit): List<TerminalMenuItem> {
    val files = listOf(
        DSiWareTitleFileType.PUBLIC_SAV to hasPublicSavFile(),
        DSiWareTitleFileType.PRIVATE_SAV to hasPrivateSavFile(),
        DSiWareTitleFileType.BANNER_SAV to hasBannerSavFile(),
    )
    return files.map { (type, exists) ->
        TerminalMenuItem(type.fileName, exists) {
            onOpenMenu(DSiWareItemDropdownMenu.NONE)
            onPick(type)
        }
    }
}

@Preview(showBackground = true)
@Preview(showBackground = true, uiMode = UI_MODE_NIGHT_YES)
@Composable
private fun PreviewDSiWareItem() {
    val bitmap = createBitmap(1, 1).apply { this[0, 0] = 0xFF777777.toInt() }

    MelonTheme {
        DSiWareItem(
            item = DSiWareTitle("Highway 4: Mediocre Racing", "Playpark", 0, ByteArray(0), 0, 0, 0),
            onDeleteClicked = { },
            onImportFile = { },
            onExportFile = { },
            retrieveTitleIcon = { RomIcon(bitmap, RomIconFiltering.NONE) },
        )
    }
}
