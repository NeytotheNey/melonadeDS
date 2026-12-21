package me.magnum.melonds.ui.romlist.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.paneTitle
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.ui.common.pixel.FlatMenuRow
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonBadge
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelHint
import me.magnum.melonds.ui.common.pixel.PixelHintRow
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.blockTouchesBehind
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.pixel.touchTargetCells
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.RomLibraryFilter

private val TwoColumnsMinWidth = 440.dp

// Sizes in cells
private const val PAGE_PADDING = 8
private const val SECTION_GAP = 6
private const val ROW_GAP = 4
private const val ROW_HEIGHT = 28

/** A panel that covers the library until it's closed. */
enum class LibraryPanel {
    SORT_FILTER,
    MORE,
}

/** A full-size page over the library: [header] with a close tile beside it, [content], and the hints while keys are in use. */
@Composable
internal fun LibraryPage(title: String, tag: String, onClose: () -> Unit, modifier: Modifier = Modifier, header: @Composable (Modifier) -> Unit, content: @Composable (Modifier) -> Unit) {
    BackHandler(onBack = onClose)
    val keyboardController = LocalSoftwareKeyboardController.current
    LaunchedEffect(Unit) {
        // A touch leaves the focus in the search field under this, and the keyboard with it
        keyboardController?.hide()
    }
    Column(
        modifier
            .testTag(tag)
            .semantics { paneTitle = title }
            .fillMaxSize()
            .background(PixelTheme.palette.background)
            .blockTouchesBehind()
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .padding(cellsDp(PAGE_PADDING)),
        verticalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP)),
    ) {
        Row(Modifier.fillMaxWidth()) {
            header(Modifier.weight(1f))
            val closeDescription = stringResource(R.string.close)
            // For touch only, as a controller has B
            PixelButton(
                onClick = onClose,
                modifier = Modifier
                    .testTag("library_close")
                    .semantics { contentDescription = closeDescription }
                    .focusProperties { canFocus = false }
                    .size(cellsDp(touchTargetCells())),
            ) {
                PixelIconImage(PixelIcons.CLOSE)
            }
        }
        content(Modifier.weight(1f))
        if (LocalInputModeManager.current.inputMode == InputMode.Keyboard) {
            PixelHintRow {
                PixelHint(stringResource(R.string.pixel_hint_select)) { PixelButtonBadge("A", PixelButtonColors.A) }
                PixelHint(stringResource(R.string.pixel_hint_back)) { PixelButtonBadge("B", PixelButtonColors.B) }
            }
        }
    }
}

@Composable
private fun PanelTitle(title: String, modifier: Modifier) {
    PixelText(title, modifier.padding(vertical = cellsDp(ROW_GAP)), style = PixelTheme.typography.title, maxLines = 1)
}

/** The sort orders and filters as rows with a check mark; choosing the order in use turns it around, and a choice is for the caller to close the panel on. */
@Composable
internal fun SortFilterPanel(
    sortingMode: SortingMode,
    sortingOrder: SortingOrder,
    onSortChange: (SortingMode) -> Unit,
    filter: RomLibraryFilter,
    onFilterChange: (RomLibraryFilter) -> Unit,
    onClose: () -> Unit,
) {
    val title = stringResource(R.string.rom_library_sort_and_filter)
    val firstFocusRequester = rememberKeyFocusRequester()
    val sortRows = @Composable {
        PanelSection(stringResource(R.string.rom_library_sort)) {
            SortingMode.entries.forEach { mode ->
                SortRow(mode, sortingOrder.takeIf { mode == sortingMode }, mode != SortingMode.entries.last(), if (mode == sortingMode) Modifier.focusRequester(firstFocusRequester) else Modifier) {
                    onSortChange(mode)
                }
            }
        }
    }
    val filterRows = @Composable {
        PanelSection(stringResource(R.string.rom_library_filter)) {
            RomLibraryFilter.entries.forEach { option ->
                FilterRow(option, option == filter, option != RomLibraryFilter.entries.last()) {
                    onFilterChange(option)
                }
            }
        }
    }
    LibraryPage(title, "library_sort_panel", onClose, header = { PanelTitle(title, it) }) { modifier ->
        BoxWithConstraints(modifier.verticalScroll(rememberScrollState())) {
            if (maxWidth >= TwoColumnsMinWidth) {
                Row(horizontalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP))) {
                    Box(Modifier.weight(1f)) { sortRows() }
                    Box(Modifier.weight(1f)) { filterRows() }
                }
            } else {
                Column(verticalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP))) {
                    sortRows()
                    filterRows()
                }
            }
        }
    }
}

@Composable
private fun PanelSection(label: String, rows: @Composable () -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP))) {
        PixelText(label.uppercase(), style = PixelTheme.typography.caps, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
        Column { rows() }
    }
}

// [order] is null for the mode that isn't in use
@Composable
private fun SortRow(mode: SortingMode, order: SortingOrder?, divider: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val orderText = order?.let { stringResource(if (it == SortingOrder.ASCENDING) R.string.rom_library_ascending else R.string.rom_library_descending) }
    PanelRow(
        tag = "library_sort_${mode.name.lowercase()}",
        title = stringResource(mode.label()),
        onClick = onClick,
        modifier = modifier.semantics {
            selected = order != null
            orderText?.let { stateDescription = it }
        },
        divider = divider,
    ) {
        if (order != null) {
            PixelIconImage(if (order == SortingOrder.ASCENDING) PixelIcons.ARROW_UP else PixelIcons.ARROW_DOWN)
            PixelIconImage(PixelIcons.CHECK)
        }
    }
}

@Composable
private fun FilterRow(option: RomLibraryFilter, isSelected: Boolean, divider: Boolean, onClick: () -> Unit) {
    PanelRow("library_filter_${option.name.lowercase()}", stringResource(option.label()), onClick = onClick, modifier = Modifier.semantics { selected = isSelected }, divider = divider) {
        if (isSelected) {
            PixelIconImage(PixelIcons.CHECK)
        }
    }
}

/** Everything that isn't about one game: the app's settings, DSiWare, a refresh and the firmware. */
@Composable
internal fun MorePanel(
    onNavigateToSettings: () -> Unit,
    onNavigateToDsiWareManager: () -> Unit,
    onRefresh: () -> Unit,
    onFirmwareBoot: (ConsoleType) -> Unit,
    onClose: () -> Unit,
) {
    val title = stringResource(R.string.rom_library_more)
    val firstFocusRequester = rememberKeyFocusRequester()
    val closeAnd = { action: () -> Unit ->
        {
            onClose()
            action()
        }
    }
    LibraryPage(title, "library_more_panel", onClose, header = { PanelTitle(title, it) }) { modifier ->
        Column(modifier.verticalScroll(rememberScrollState())) {
            PanelRow("library_settings", stringResource(R.string.settings), closeAnd(onNavigateToSettings), Modifier.focusRequester(firstFocusRequester), PixelIcons.GEAR, stringResource(R.string.pause_menu_settings_summary))
            PanelRow("library_dsiware_manager", stringResource(R.string.dsiware_manager), closeAnd(onNavigateToDsiWareManager), icon = PixelIcons.CARTRIDGE, summary = stringResource(R.string.rom_library_dsiware_summary))
            PanelRow("library_refresh", stringResource(R.string.action_refresh_rom_list), closeAnd(onRefresh), icon = PixelIcons.REFRESH, summary = stringResource(R.string.rom_library_refresh_summary))
            PanelRow("library_boot_ds", stringResource(R.string.action_boot_ds_firmware), closeAnd { onFirmwareBoot(ConsoleType.DS) }, icon = PixelIcons.CONSOLE, summary = stringResource(R.string.rom_library_boot_ds_summary))
            PanelRow("library_boot_dsi", stringResource(R.string.action_boot_dsi_firmware), closeAnd { onFirmwareBoot(ConsoleType.DSi) }, icon = PixelIcons.CONSOLE, summary = stringResource(R.string.rom_library_boot_dsi_summary), divider = false)
        }
    }
}

/** A flat menu row that takes the focus of D-pads, with a line under it if it has a [divider]; [trailing] gets the color of the summary. */
@Composable
internal fun PanelRow(
    tag: String,
    title: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: PixelIcon? = null,
    summary: String? = null,
    divider: Boolean = true,
    trailing: (@Composable (detailColor: Color) -> Unit)? = null,
) {
    val focus = rememberPixelFocus()
    FlatMenuRow(
        icon = icon,
        title = title,
        summary = summary,
        focused = focus.showsRing,
        onClick = onClick,
        modifier = modifier.testTag(tag).then(focus.modifier).heightIn(min = cellsDp(ROW_HEIGHT)),
        divider = divider,
        trailing = trailing,
    )
}
