package me.magnum.melonds.ui.romlist.ui

import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.libraryControlFocus
import me.magnum.melonds.ui.common.pixel.FOCUS_MARGIN
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonBadge
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelHint
import me.magnum.melonds.ui.common.pixel.PixelHintRow
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelTab
import me.magnum.melonds.ui.common.pixel.PixelTabRow
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.pixel.touchTargetCells
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.romlist.LIBRARY_VIEWS
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.splitAppName

// Sizes in cells
private const val TILE_GAP = 2
private const val HEADER_GAP = 6
private const val FIELD_PADDING = 5
private const val VIEW_TILE_WIDTH = 18
private const val VIEW_TILE_HEIGHT = 20

private const val PLACEHOLDER_ALPHA = 0.7f

/** The app's name over the library's [status], with the view, search, sort and "more" tiles on the right. */
@Composable
internal fun LibraryHeader(
    status: String?,
    viewMode: RomListViewMode,
    onViewModeChange: (RomListViewMode) -> Unit,
    onSearchClick: () -> Unit,
    onSortFilterClick: () -> Unit,
    onMoreClick: () -> Unit,
) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(TILE_GAP))) {
        Column(Modifier.weight(1f).padding(end = cellsDp(HEADER_GAP))) {
            AppTitle()
            status?.let { PixelText(it, style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1) }
        }
        // Without a folder there is nothing to view, search or sort
        if (status != null) {
            Row {
                LIBRARY_VIEWS.forEach { ViewTile(it, isOpen = it == viewMode) { onViewModeChange(it) } }
            }
            HeaderTile(PixelIcons.SEARCH, stringResource(R.string.action_search_roms), "library_search", onSearchClick)
            HeaderTile(PixelIcons.FILTER, stringResource(R.string.rom_library_sort_and_filter), "library_sort", onSortFilterClick)
        }
        HeaderTile(PixelIcons.MORE, stringResource(R.string.action_more_options), "library_more", onMoreClick)
    }
}

/** The app's name with "DS" in the focus color, keeping a build type's suffix. */
@Composable
private fun AppTitle() {
    val name = stringResource(R.string.app_name)
    val parts = splitAppName(name)
    val style = PixelTheme.typography.title
    // One name for screen readers, though it's drawn in parts
    Row(
        Modifier.clearAndSetSemantics {
            contentDescription = name
            heading()
        },
    ) {
        PixelText(parts.prefix, style = style, maxLines = 1)
        PixelText(parts.accent, style = style, ink = PixelInk(PixelTheme.palette.focus, LocalPixelInk.current.shadow), maxLines = 1)
        PixelText(parts.suffix, style = style, maxLines = 1)
    }
}

/** A small tile that opens the view [mode], in the accent color while it's the open one. */
@Composable
private fun ViewTile(mode: RomListViewMode, isOpen: Boolean, onClick: () -> Unit) {
    val focus = rememberPixelFocus()
    val palette = PixelTheme.palette
    val description = stringResource(mode.label())
    PixelButton(
        onClick = onClick,
        modifier = Modifier
            .testTag("library_view_${mode.name.lowercase()}")
            .semantics {
                contentDescription = description
                selected = isOpen
            }
            .libraryControlFocus(remember { FocusRequester() })
            .then(focus.modifier)
            .size(cellsDp(VIEW_TILE_WIDTH), cellsDp(VIEW_TILE_HEIGHT)),
        colors = if (isOpen) palette.accent else palette.tiles,
        focused = focus.showsRing,
    ) {
        PixelIconImage(mode.icon())
    }
}

@Composable
private fun HeaderTile(icon: PixelIcon, description: String, tag: String, onClick: () -> Unit) {
    val focus = rememberPixelFocus()
    PixelButton(
        onClick = onClick,
        modifier = Modifier
            .testTag(tag)
            .semantics { contentDescription = description }
            .libraryControlFocus(remember { FocusRequester() })
            .then(focus.modifier)
            .size(cellsDp(touchTargetCells())),
        focused = focus.showsRing,
    ) {
        PixelIconImage(icon)
    }
}

/** The search field in place of the header, with a tile that closes it; [onGoToResults] is for D-pad down, and the keyboard's search key while keys are in use. */
@Composable
internal fun LibrarySearchBar(query: String, onQueryChange: (String) -> Unit, fieldFocusRequester: FocusRequester, onGoToResults: () -> Unit, onClose: () -> Unit) {
    LaunchedEffect(Unit) {
        fieldFocusRequester.requestFocus()
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(TILE_GAP))) {
        SearchField(query, onQueryChange, onGoToResults, Modifier.weight(1f).height(cellsDp(touchTargetCells())).libraryControlFocus(fieldFocusRequester))
        HeaderTile(PixelIcons.CLOSE, stringResource(R.string.close), "library_search_close", onClose)
    }
}

@Composable
private fun SearchField(query: String, onQueryChange: (String) -> Unit, onGoToResults: () -> Unit, modifier: Modifier) {
    val keyboardController = LocalSoftwareKeyboardController.current
    val inputModeManager = LocalInputModeManager.current
    val palette = PixelTheme.palette
    val style = PixelTheme.typography.body
    var isFocused by remember { mutableStateOf(false) }
    BasicTextField(
        value = query,
        onValueChange = onQueryChange,
        modifier = modifier
            .testTag("library_search_field")
            .onFocusChanged { isFocused = it.isFocused }
            // The field would take it to move its cursor
            .onPreviewKeyEvent {
                if (it.key == Key.DirectionDown && it.type == KeyEventType.KeyDown) onGoToResults()
                it.key == Key.DirectionDown
            },
        textStyle = style.copy(color = LocalPixelInk.current.color),
        cursorBrush = SolidColor(palette.focus),
        singleLine = true,
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
        keyboardActions = KeyboardActions(
            onSearch = {
                keyboardController?.hide()
                if (inputModeManager.inputMode == InputMode.Keyboard) onGoToResults()
            },
        ),
        decorationBox = { field ->
            // A margin as wide as a tile's, so the field lines up with the tile beside it
            Row(
                Modifier
                    .padding(cellsDp(FOCUS_MARGIN))
                    .background(Color(palette.tiles.base))
                    .border(cellsDp(1), if (isFocused) palette.focus else palette.muted)
                    .padding(horizontal = cellsDp(FIELD_PADDING)),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(cellsDp(FIELD_PADDING)),
            ) {
                PixelIconImage(PixelIcons.SEARCH)
                Box(Modifier.weight(1f)) {
                    if (query.isEmpty()) {
                        PixelText(stringResource(R.string.hint_search_roms), Modifier.alpha(PLACEHOLDER_ALPHA), style, maxLines = 1)
                    }
                    field()
                }
            }
        },
    )
}

/** The library's tabs; the [openTab] is where the focus goes from the tiles. */
@Composable
internal fun LibraryTabs(openTab: LibraryTab, onTabChange: (LibraryTab) -> Unit) {
    val openTabFocusRequester = LocalLibraryFocus.current?.openTabFocusRequester
    PixelTabRow("library_tab_prev", "library_tab_next", onStep = { onTabChange(openTab.step(it)) }) {
        LibraryTab.entries.forEach { tab ->
            val isOpen = tab == openTab
            val ownFocusRequester = remember { FocusRequester() }
            val focus = rememberPixelFocus()
            PixelTab(
                text = stringResource(tab.label()),
                selected = isOpen,
                onClick = { onTabChange(tab) },
                modifier = Modifier
                    .testTag("library_tab_${tab.name.lowercase()}")
                    .libraryControlFocus(if (isOpen && openTabFocusRequester != null) openTabFocusRequester else ownFocusRequester)
                    .then(focus.modifier)
                    .weight(1f)
                    .fillMaxHeight(),
                focused = focus.showsRing,
            )
        }
    }
}

@StringRes
private fun RomListViewMode.label(): Int = when (this) {
    RomListViewMode.LIST -> R.string.rom_list_view_list
    RomListViewMode.GRID -> R.string.rom_list_view_grid
    RomListViewMode.MOSAIC -> R.string.rom_list_view_mosaic
}

private fun RomListViewMode.icon(): PixelIcon = if (this == RomListViewMode.LIST) PixelIcons.LIST_VIEW else PixelIcons.GRID_VIEW

/** The library's controller hints: A Open, X Search, Y Sort and filter, L R System and START More; only A and START do anything without [hasGames]. */
@Composable
internal fun LibraryHints(hasGames: Boolean, modifier: Modifier) {
    PixelHintRow(modifier) {
        PixelHint(stringResource(if (hasGames) R.string.rom_library_hint_open else R.string.pixel_hint_select)) { PixelButtonBadge("A", PixelButtonColors.A) }
        if (hasGames) {
            PixelHint(stringResource(R.string.rom_library_hint_search)) { PixelButtonBadge("X", PixelButtonColors.X) }
            PixelHint(stringResource(R.string.rom_library_sort_and_filter)) { PixelButtonBadge("Y", PixelButtonColors.Y) }
            PixelHint(stringResource(R.string.rom_library_hint_system)) {
                PixelButtonBadge("L")
                PixelButtonBadge("R")
            }
        }
        PixelHint(stringResource(R.string.rom_library_more)) { PixelButtonBadge("START") }
    }
}
