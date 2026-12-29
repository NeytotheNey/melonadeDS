package me.magnum.melonds.ui.romlist.ui

import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.compose.foundation.Image
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.compositeOver
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.constrainWidth
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.ui.common.component.romlist.LibraryFocus
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.component.romlist.libraryControlFocus
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.ControlLook
import me.magnum.melonds.ui.common.terminal.TerminalSegment
import me.magnum.melonds.ui.common.terminal.TerminalTabRow
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.controlBox
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.next
import me.magnum.melonds.ui.romlist.splitAppName

/** The gap between the two parts of a label, such as a tab and its count. */
private val LABEL_GAP = 8.dp
private val CLOSE_PADDING = 10.dp

/** What the controls show and do. */
internal class LibraryControls(
    val tabCounts: Map<LibraryTab, Int>,
    val viewMode: RomListViewMode,
    val isFiltered: Boolean,
    val onViewModeChange: (RomListViewMode) -> Unit,
    val onSearchQueryChange: (String?) -> Unit,
    /** The menu of the last button, which START also opens over the search field; it opens at the box it is in. */
    val moreMenu: @Composable () -> Unit,
)

/** The app's name with "DS" in the accent color where that can be read, and at the end the [version]; where they don't fit, first the version goes and then a build type's suffix. */
@Composable
internal fun AppTitle(style: TextStyle, modifier: Modifier = Modifier, version: String? = null) {
    val name = stringResource(R.string.app_name)
    val parts = splitAppName(name)
    val colors = TerminalTheme.colors
    val part = @Composable { text: String, color: Color -> TerminalText(text, style = style, color = color, maxLines = 1) }
    Layout(
        content = {
            // The parts of the name keep their order in a right-to-left layout
            CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
                Row {
                    part(parts.prefix, colors.ink)
                    part(parts.accent, if (colors.dark) colors.accent else colors.ink)
                }
                part(parts.suffix, colors.ink)
            }
            TerminalText(version.orEmpty(), style = TerminalTheme.typography.mono12, color = colors.dim, maxLines = 1)
        },
        // One name for screen readers, though it's drawn in parts
        modifier = modifier.clearAndSetSemantics {
            contentDescription = listOfNotNull(name, version).joinToString(" ")
            heading()
        },
    ) { measurables, constraints ->
        val (base, suffix, number) = measurables.map { it.measure(Constraints()) }
        val shown = titleParts(constraints.maxWidth, base.width, suffix.width, number.width, VERSION_GAP.roundToPx())
        val nameWidth = base.width + if (shown.suffix) suffix.width else 0
        val width = constraints.constrainWidth(if (version != null) constraints.maxWidth else nameWidth)
        layout(width, maxOf(base.height, constraints.minHeight)) {
            val nameStart = if (layoutDirection == LayoutDirection.Ltr) 0 else width - nameWidth
            base.place(nameStart, 0)
            if (shown.suffix) suffix.place(nameStart + base.width, 0)
            if (shown.version) number.placeRelative(width - number.width, (base.height - number.height) / 2)
        }
    }
}

private val VERSION_GAP = 8.dp

/** Which of the title's lesser parts have room beside the name. */
internal data class TitleParts(val suffix: Boolean, val version: Boolean)

/** The version, with [gap] before it, only shows where the whole name fits too. */
internal fun titleParts(room: Int, name: Int, suffix: Int, version: Int, gap: Int): TitleParts {
    return TitleParts(suffix = name + suffix <= room, version = name + suffix + gap + version <= room)
}

/** The labels' widths for [planControls], measured, since a language or font scale can widen them. */
@Composable
internal fun rememberControlLabels(tabCounts: Map<LibraryTab, Int>): ControlLabels {
    val tabs = LibraryTab.entries.map { stringResource(it.label()).terminalCaps() to tabCounts[it]?.toString() }
    val style = TerminalTheme.typography.mono13.spaced()
    val close = stringResource(R.string.close).terminalCaps()
    val measurer = rememberTextMeasurer()
    val density = LocalDensity.current
    return remember(tabs, close, style, density) {
        fun width(text: String): Dp = with(density) { measurer.measure(text, style, softWrap = false, maxLines = 1).size.width.toDp() } + 1.dp
        ControlLabels(
            tab = tabs.maxOf { width(it.first) },
            countedTab = tabs.maxOf { (name, count) -> width(name) + if (count != null) LABEL_GAP + width(count) else 0.dp },
            close = (width(close) + CLOSE_PADDING * 2).coerceAtLeast(CONTROL_HEIGHT),
        )
    }
}

/** The find, sort, view and more buttons, or the search field, over the tabs with their counts, or beside them where the [plan] has one row; without [hasLibrary] there is only the last button. */
@Composable
internal fun LibraryControlRows(state: LibraryScreenState, plan: ControlPlan, hasLibrary: Boolean, controls: LibraryControls, onCloseSearch: () -> Unit, modifier: Modifier) {
    if (!hasLibrary) {
        Row(modifier, horizontalArrangement = Arrangement.End) { MoreButton(state, controls, Modifier) }
        return
    }
    val tabs = @Composable { LibraryTabs(state.tab, plan, controls.tabCounts, state::chooseTab, Modifier.width(plan.tabs)) }
    val buttons = @Composable { buttonsModifier: Modifier, searchModifier: Modifier ->
        if (state.isSearchActive) {
            Box(searchModifier) {
                LibrarySearchBar(
                    query = state.searchQuery,
                    onQueryChange = { query ->
                        state.changeQuery(query)
                        controls.onSearchQueryChange(query)
                    },
                    focus = state.focus,
                    isOverGames = plan.isOneRow,
                    onGoToResults = state::goToResults,
                    onClose = onCloseSearch,
                    modifier = Modifier.fillMaxWidth(),
                )
                Box(Modifier.align(Alignment.BottomEnd)) { controls.moreMenu() }
            }
        } else {
            LibraryButtons(state, controls, buttonsModifier)
        }
    }
    if (plan.isOneRow) {
        FocusRow {
            Row(modifier, horizontalArrangement = Arrangement.SpaceBetween) {
                tabs()
                buttons(Modifier.width(BUTTONS_WIDTH), Modifier.weight(1f).padding(start = ONE_ROW_GAP))
            }
        }
        return
    }
    Column(modifier, verticalArrangement = Arrangement.spacedBy(CONTROL_GAP), horizontalAlignment = Alignment.End) {
        // Back to the tab that up from the games goes to
        FocusRow(downFocusRequester = state.focus.openTabFocusRequester) { buttons(Modifier.width(plan.row), Modifier.fillMaxWidth()) }
        // From the last tab, the close button is nearer than the search field
        FocusRow(upFocusRequester = state.focus.searchFocusRequester.takeIf { state.isSearchActive }) { tabs() }
    }
}

/** The library's tabs; the [openTab] is where the focus goes from the games. */
@Composable
private fun LibraryTabs(openTab: LibraryTab, plan: ControlPlan, counts: Map<LibraryTab, Int>, onTabChange: (LibraryTab) -> Unit, modifier: Modifier) {
    val openTabFocusRequester = LocalLibraryFocus.current?.openTabFocusRequester
    val colors = TerminalTheme.colors
    TerminalTabRow("library_tab_prev", "library_tab_next", onStep = { onTabChange(openTab.step(it)) }, modifier = modifier, showSteps = plan.steps) {
        LibraryTab.entries.forEach { tab ->
            val isOpen = tab == openTab
            val ownFocusRequester = remember { FocusRequester() }
            val focus = rememberPixelFocus()
            val focused = focus.showsRing
            TerminalSegment(
                text = stringResource(tab.label()),
                selected = isOpen,
                onClick = { onTabChange(tab) },
                modifier = Modifier
                    .testTag("library_tab_${tab.name.lowercase()}")
                    .libraryControlFocus(if (isOpen && openTabFocusRequester != null) openTabFocusRequester else ownFocusRequester)
                    .then(focus.modifier)
                    .then(
                        when {
                            // A segment that isn't picked is clear, and here a picture can be behind it
                            !isOpen -> Modifier.terminalBox(if (focused) colors.rowFill else colors.ground)
                            // Can have the color of the letters of the name that moves under it
                            plan.isOneRow -> Modifier.frameAround(colors.ground)
                            else -> Modifier
                        },
                    )
                    .weight(1f),
                detail = counts[tab]?.toString().takeIf { plan.counts },
                focused = focused,
            )
        }
    }
}

/** A frame just outside the bounds, which keep their size. */
private fun Modifier.frameAround(color: Color): Modifier = drawBehind {
    val width = linePx(2.dp)
    drawRect(color, Offset(-width, -width), Size(size.width + width * 2, size.height + width * 2))
}

@Composable
private fun LibraryButtons(state: LibraryScreenState, controls: LibraryControls, modifier: Modifier) {
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(CONTROL_GAP)) {
        val share = Modifier.weight(1f)
        IconButton(
            icon = R.drawable.ic_library_find,
            description = stringResource(R.string.action_search_roms),
            tag = "library_search",
            modifier = share,
            onClick = state::openSearch,
        )
        IconButton(
            icon = R.drawable.ic_library_sort,
            description = stringResource(R.string.rom_library_sort_and_filter),
            tag = "library_sort",
            modifier = share,
            isMarked = controls.isFiltered,
            onClick = { state.openPanel(LibraryPanel.SORT_FILTER) },
        )
        val viewName = stringResource(controls.viewMode.label())
        // The icon and the tag are of the view it opens
        val nextView = controls.viewMode.next()
        IconButton(
            icon = nextView.icon(),
            description = stringResource(R.string.terminal_library_view),
            tag = "library_view_${nextView.name.lowercase()}",
            modifier = share.semantics { stateDescription = viewName },
            onClick = { controls.onViewModeChange(nextView) },
        )
        MoreButton(state, controls, share)
    }
}

@Composable
private fun MoreButton(state: LibraryScreenState, controls: LibraryControls, modifier: Modifier) {
    Box(modifier, propagateMinConstraints = true) {
        IconButton(
            icon = R.drawable.ic_library_more,
            description = stringResource(R.string.action_more_options),
            tag = "library_more",
            modifier = Modifier,
            onClick = { state.openPanel(LibraryPanel.MORE) },
        )
        controls.moreMenu()
    }
}

@Composable
private fun IconButton(@DrawableRes icon: Int, description: String, tag: String, modifier: Modifier, isMarked: Boolean = false, onClick: () -> Unit) {
    ControlButton(description, tag, modifier, isMarked, onClick) { ink ->
        Image(painterResource(icon), contentDescription = null, colorFilter = ColorFilter.tint(ink))
    }
}

/** A button as tall as the tabs, on the theme's ground also over a picture; [isMarked] puts a small filled square in its corner. */
@Composable
private fun ControlButton(description: String, tag: String, modifier: Modifier, isMarked: Boolean = false, onClick: () -> Unit, content: @Composable (ink: Color) -> Unit) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val focused = focus.showsRing
    val fill = if (focused) colors.rowFill else if (pressed) colors.pressed.compositeOver(colors.ground) else colors.ground
    val ink = if (focused || pressed) colors.ink else colors.segmentText
    Box(
        modifier
            .testTag(tag)
            .libraryControlFocus(remember { FocusRequester() })
            .then(focus.modifier)
            .controlBox(ControlLook(fill, colors.segmentLine, ink), focused = false, focusColor = colors.ink)
            .then(if (focused) Modifier.terminalBox(border = colors.rowBar, borderWidth = 2.dp) else Modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .semantics { contentDescription = description }
            .widthIn(min = CONTROL_HEIGHT)
            .heightIn(min = CONTROL_HEIGHT),
        contentAlignment = Alignment.Center,
    ) {
        content(ink)
        if (isMarked) SelectedMark(Modifier.align(Alignment.TopEnd).padding(5.dp))
    }
}

/** The search field with a button that closes it; [onGoToResults] is for D-pad down, and the keyboard's search key while keys are in use, which leaves the focus in the field when there are none; down does the same from the button when the bar [isOverGames] and not over the tabs. */
@Composable
private fun LibrarySearchBar(query: String, onQueryChange: (String) -> Unit, focus: LibraryFocus, isOverGames: Boolean, onGoToResults: (staysInField: Boolean) -> Unit, onClose: () -> Unit, modifier: Modifier) {
    LaunchedEffect(Unit) {
        focus.onSearchFieldShown()
    }
    val keyboardController = LocalSoftwareKeyboardController.current
    val inputModeManager = LocalInputModeManager.current
    val downToResults = Modifier.onPreviewKeyEvent {
        if (it.key == Key.DirectionDown && it.type == KeyEventType.KeyDown) onGoToResults(false)
        it.key == Key.DirectionDown
    }
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(CONTROL_GAP)) {
        TerminalSearchField(
            query = query,
            hint = stringResource(R.string.hint_search_roms),
            onQueryChange = onQueryChange,
            onSearch = {
                keyboardController?.hide()
                if (inputModeManager.inputMode == InputMode.Keyboard) onGoToResults(true)
            },
            modifier = Modifier
                .weight(1f)
                .testTag("library_search_field")
                .libraryControlFocus(focus.searchFocusRequester)
                // The field would take it to move its cursor
                .then(downToResults),
        )
        val close = stringResource(R.string.close)
        ControlButton(close, tag = "library_search_close", if (isOverGames) downToResults else Modifier, onClick = onClose) { ink ->
            TerminalText(close.terminalCaps(), Modifier.clearAndSetSemantics {}.padding(horizontal = CLOSE_PADDING), TerminalTheme.typography.mono13.spaced(), ink, maxLines = 1)
        }
    }
}

/** A line of text in a box on the theme's ground, as tall as the controls, with a [hint] while it is empty. */
@Composable
internal fun TerminalSearchField(query: String, hint: String, onQueryChange: (String) -> Unit, onSearch: () -> Unit, modifier: Modifier, enabled: Boolean = true) {
    val colors = TerminalTheme.colors
    val style = TerminalTheme.typography.mono14
    var isFocused by remember { mutableStateOf(false) }
    BasicTextField(
        value = query,
        onValueChange = onQueryChange,
        modifier = modifier.onFocusChanged { isFocused = it.isFocused },
        enabled = enabled,
        textStyle = style.copy(color = colors.ink),
        cursorBrush = SolidColor(if (colors.dark) colors.accent else colors.ink),
        singleLine = true,
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
        keyboardActions = KeyboardActions(onSearch = { onSearch() }),
        decorationBox = { field ->
            Box(
                Modifier
                    .terminalBox(colors.ground, if (isFocused) colors.rowBar else colors.line, borderWidth = if (isFocused) 2.dp else 1.dp)
                    .height(CONTROL_HEIGHT)
                    .padding(horizontal = 12.dp),
                contentAlignment = Alignment.CenterStart,
            ) {
                if (query.isEmpty()) TerminalText(hint, style = style, color = colors.dim, maxLines = 1)
                field()
            }
        },
    )
}

@StringRes
private fun RomListViewMode.label(): Int = when (this) {
    RomListViewMode.LIST -> R.string.rom_list_view_list
    RomListViewMode.TILES -> R.string.terminal_library_view_grid
    RomListViewMode.GRID, RomListViewMode.MOSAIC -> R.string.terminal_library_view_art
}

@DrawableRes
private fun RomListViewMode.icon(): Int = when (this) {
    RomListViewMode.LIST -> R.drawable.ic_library_list
    RomListViewMode.TILES -> R.drawable.ic_library_grid
    RomListViewMode.GRID, RomListViewMode.MOSAIC -> R.drawable.ic_library_art
}
