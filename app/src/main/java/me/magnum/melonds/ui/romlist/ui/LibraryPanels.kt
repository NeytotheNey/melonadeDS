package me.magnum.melonds.ui.romlist.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.paneTitle
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.ui.common.pixel.blockTouchesBehind
import me.magnum.melonds.ui.common.pixel.rememberKeyFocusRequester
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalDashedLine
import me.magnum.melonds.ui.common.terminal.TerminalFlatRow
import me.magnum.melonds.ui.common.terminal.TerminalHint
import me.magnum.melonds.ui.common.terminal.TerminalHints
import me.magnum.melonds.ui.common.terminal.TerminalMenu
import me.magnum.melonds.ui.common.terminal.TerminalMenuItem
import me.magnum.melonds.ui.common.terminal.TerminalRowEnd
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalKeysInUse
import me.magnum.melonds.ui.romlist.LibraryKeys
import me.magnum.melonds.ui.romlist.RomLibraryFilter

private val TwoColumnsMinWidth = 480.dp

private val PAGE_PADDING = 20.dp
private val NARROW_PAGE_PADDING = 12.dp
private val SECTION_GAP = 16.dp
// Longer rows would leave a value far from its title
private val PAGE_WIDTH = 860.dp

/** What is open over the library until it's closed: a page that covers it, or the menu of the last button. */
enum class LibraryPanel {
    SORT_FILTER,
    MORE,
}

/** A full-size page over the library: [header] with a close button beside it, [content], and in a wide window the hints while keys are in use. */
@Composable
internal fun LibraryPage(title: String, tag: String, onClose: () -> Unit, modifier: Modifier = Modifier, header: @Composable (Modifier) -> Unit, content: @Composable (Modifier) -> Unit) {
    BackHandler(onBack = onClose)
    val keyboardController = LocalSoftwareKeyboardController.current
    LaunchedEffect(Unit) {
        // A touch leaves the focus in the search field under this, and the keyboard with it
        keyboardController?.hide()
    }
    val margin = if (hasRoomForTwoColumns()) PAGE_PADDING else NARROW_PAGE_PADDING
    Column(
        modifier
            .testTag(tag)
            .semantics { paneTitle = title }
            .fillMaxSize()
            .background(TerminalTheme.colors.ground)
            .blockTouchesBehind()
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .padding(horizontal = margin, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(SECTION_GAP),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Row(Modifier.widthIn(max = PAGE_WIDTH).fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            header(Modifier.weight(1f))
            // For touch only, as a controller has B
            TerminalBoxButton(stringResource(R.string.close), onClose, Modifier.testTag("library_close").focusProperties { canFocus = false }, compact = true)
        }
        content(Modifier.widthIn(max = PAGE_WIDTH).fillMaxWidth().weight(1f))
        TerminalHints(
            listOf(TerminalHint("A", stringResource(R.string.pixel_hint_select)), TerminalHint("B", stringResource(R.string.pixel_hint_back))),
            visible = terminalKeysInUse() && isWideWindow(),
        )
    }
}

@Composable
private fun hasRoomForTwoColumns(): Boolean = LocalWindowInfo.current.containerDpSize.width >= TwoColumnsMinWidth

/** Whether the window is wider than tall; a tall one shows no controller hints. */
@Composable
private fun isWideWindow(): Boolean = LocalWindowInfo.current.containerDpSize.let { it.width > it.height }

@Composable
private fun PanelTitle(title: String, modifier: Modifier) {
    TerminalText(title, modifier.semantics { heading() }, TerminalTheme.typography.heading, TerminalTheme.colors.ink, maxLines = 1)
}

/** What a panel's row shows at its end while it is the one in use: a small filled square, like the open tab. */
@Composable
internal fun SelectedMark(modifier: Modifier) {
    Spacer(modifier.size(10.dp).terminalBox(TerminalTheme.colors.selected))
}

/** The sort orders and filters as rows, with a filled square on those in use; choosing the order in use turns it around, and a choice is for the caller to close the panel on. */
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
        Box(modifier.verticalScroll(rememberScrollState())) {
            if (hasRoomForTwoColumns()) {
                Row(horizontalArrangement = Arrangement.spacedBy(SECTION_GAP)) {
                    Box(Modifier.weight(1f)) { sortRows() }
                    Box(Modifier.weight(1f)) { filterRows() }
                }
            } else {
                Column(verticalArrangement = Arrangement.spacedBy(SECTION_GAP)) {
                    sortRows()
                    filterRows()
                }
            }
        }
    }
}

@Composable
private fun PanelSection(label: String, rows: @Composable () -> Unit) {
    val colors = TerminalTheme.colors
    Column {
        Row(Modifier.padding(bottom = 8.dp), horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
            TerminalText(label.terminalCaps(), style = TerminalTheme.typography.mono12.spaced(), color = colors.dim, maxLines = 1)
            TerminalDashedLine(Modifier.weight(1f))
        }
        rows()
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
        end = if (orderText == null) TerminalRowEnd.None else TerminalRowEnd.Custom { ink, _ ->
            Row(Modifier.clearAndSetSemantics {}, horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
                TerminalText(orderText.terminalCaps(), style = TerminalTheme.typography.mono13, color = ink, maxLines = 1)
                SelectedMark(Modifier)
            }
        },
    )
}

@Composable
private fun FilterRow(option: RomLibraryFilter, isSelected: Boolean, divider: Boolean, onClick: () -> Unit) {
    PanelRow(
        tag = "library_filter_${option.name.lowercase()}",
        title = stringResource(option.label()),
        onClick = onClick,
        modifier = Modifier.semantics { selected = isSelected },
        divider = divider,
        end = if (isSelected) TerminalRowEnd.Custom { _, _ -> SelectedMark(Modifier) } else TerminalRowEnd.None,
    )
}

/** Everything that isn't about one game, in a menu at the place it is called from: the app's settings, DSiWare, a refresh and the firmware. */
@Composable
internal fun MoreMenu(
    state: LibraryScreenState,
    keys: LibraryKeys,
    onNavigateToSettings: () -> Unit,
    onNavigateToDsiWareManager: () -> Unit,
    onRefresh: () -> Unit,
    onFirmwareBoot: (ConsoleType) -> Unit,
) {
    val item = @Composable { text: Int, action: () -> Unit ->
        TerminalMenuItem(stringResource(text)) {
            state.closePanel()
            action()
        }
    }
    TerminalMenu(
        expanded = state.panel == LibraryPanel.MORE,
        onDismissRequest = state::closePanel,
        items = listOf(
            item(R.string.settings, onNavigateToSettings),
            item(R.string.dsiware_manager, onNavigateToDsiWareManager),
            item(R.string.action_refresh_rom_list, onRefresh),
            item(R.string.action_boot_ds_firmware) { onFirmwareBoot(ConsoleType.DS) },
            item(R.string.action_boot_dsi_firmware) { onFirmwareBoot(ConsoleType.DSi) },
        ),
        // The menu's window gets the keys in place of the activity, and Android would turn START into a press of A
        modifier = Modifier.onPreviewKeyEvent { keys.handle(it.nativeKeyEvent.keyCode, it.type == KeyEventType.KeyDown, it.nativeKeyEvent.repeatCount) },
    )
}

/** A flat menu row that takes the focus of D-pads, with a line under it if it has a [divider]. */
@Composable
internal fun PanelRow(
    tag: String,
    title: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    summary: String? = null,
    divider: Boolean = true,
    end: TerminalRowEnd = TerminalRowEnd.Arrow,
) {
    val focus = rememberPixelFocus()
    TerminalFlatRow(
        title = title,
        onClick = onClick,
        modifier = modifier.testTag(tag).then(focus.modifier),
        summary = summary,
        end = end,
        focused = focus.showsRing,
        divider = divider,
        minHeight = if (summary != null) 68.dp else 56.dp,
        titleLines = 2,
        summaryLines = 2,
    )
}
