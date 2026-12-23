package me.magnum.melonds.ui.romlist.ui

import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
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
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInputModeManager
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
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
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.other
import me.magnum.melonds.ui.romlist.splitAppName

/** The gap between the two parts of a label, such as a tab and its count. */
private val LABEL_GAP = 8.dp

/** What the controls show and do. */
internal class LibraryControls(
    val tabCounts: Map<LibraryTab, Int>,
    val viewMode: RomListViewMode,
    val isFiltered: Boolean,
    val onViewModeChange: (RomListViewMode) -> Unit,
    val onSearchQueryChange: (String?) -> Unit,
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
internal fun rememberControlLabels(tabCounts: Map<LibraryTab, Int>, viewMode: RomListViewMode): ControlLabels {
    val tabs = LibraryTab.entries.map { stringResource(it.label()).terminalCaps() to tabCounts[it]?.toString() }
    val buttons = listOf(R.string.terminal_library_find, R.string.rom_library_sort, R.string.terminal_library_view, R.string.rom_library_more).map { stringResource(it).terminalCaps() }
    val view = stringResource(R.string.terminal_library_view).terminalCaps()
    val viewName = stringResource(viewMode.label()).terminalCaps()
    val style = TerminalTheme.typography.mono13.spaced()
    val measurer = rememberTextMeasurer()
    val density = LocalDensity.current
    return remember(tabs, buttons, view, viewName, style, density) {
        fun width(text: String): Dp = with(density) { measurer.measure(text, style, softWrap = false, maxLines = 1).size.width.toDp() } + 1.dp
        ControlLabels(
            tab = tabs.maxOf { width(it.first) },
            countedTab = tabs.maxOf { (name, count) -> width(name) + if (count != null) LABEL_GAP + width(count) else 0.dp },
            button = buttons.maxOf(::width),
            namedView = width(view) + LABEL_GAP + width(viewName),
        )
    }
}

/** The tabs with their counts and the find, sort, view and more buttons, in one row or two; without [hasLibrary] there is only the last button. */
@Composable
internal fun LibraryControlRows(state: LibraryScreenState, plan: ControlPlan, hasLibrary: Boolean, controls: LibraryControls, onCloseSearch: () -> Unit, modifier: Modifier) {
    if (!hasLibrary) {
        Row(modifier, horizontalArrangement = Arrangement.End) { MoreButton(state, plan.padding, Modifier) }
        return
    }
    val searchBar = @Composable { barModifier: Modifier ->
        LibrarySearchBar(
            query = state.searchQuery,
            onQueryChange = { query ->
                state.changeQuery(query)
                controls.onSearchQueryChange(query)
            },
            focus = state.focus,
            onGoToResults = state::goToResults,
            onClose = onCloseSearch,
            modifier = barModifier,
        )
    }
    if (plan.rows == 1) {
        FocusRow(modifier) {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                LibraryTabs(state.tab, plan, controls.tabCounts, state::chooseTab, Modifier)
                if (state.isSearchActive) {
                    Spacer(Modifier.width(CONTROL_GAP * 2))
                    searchBar(Modifier.weight(1f))
                } else {
                    Spacer(Modifier.weight(1f))
                    LibraryButtons(state, plan, controls, Modifier)
                }
            }
        }
    } else {
        Column(modifier, verticalArrangement = Arrangement.spacedBy(CONTROL_GAP)) {
            // From the last tab, the close button is nearer than the search field
            FocusRow(downFocusRequester = state.focus.searchFocusRequester.takeIf { state.isSearchActive }) {
                LibraryTabs(state.tab, plan, controls.tabCounts, state::chooseTab, Modifier)
            }
            FocusRow {
                if (state.isSearchActive) searchBar(Modifier.fillMaxWidth()) else LibraryButtons(state, plan, controls, Modifier.fillMaxWidth())
            }
        }
    }
}

/** The library's tabs; the [openTab] is where the focus goes from the games. */
@Composable
private fun LibraryTabs(openTab: LibraryTab, plan: ControlPlan, counts: Map<LibraryTab, Int>, onTabChange: (LibraryTab) -> Unit, modifier: Modifier) {
    val openTabFocusRequester = LocalLibraryFocus.current?.openTabFocusRequester
    val colors = TerminalTheme.colors
    val rowModifier = if (plan.tabs != null) modifier.width(plan.tabs) else modifier.fillMaxWidth()
    TerminalTabRow("library_tab_prev", "library_tab_next", onStep = { onTabChange(openTab.step(it)) }, modifier = rowModifier, showSteps = plan.steps) {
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
                    // Between two black lines on a game's tint, a thicker one is hard to see
                    .then(if (focused && !isOpen) Modifier.terminalBox(colors.rowFill) else Modifier)
                    .weight(1f),
                detail = counts[tab]?.toString().takeIf { plan.counts },
                focused = focused,
            )
        }
    }
}

@Composable
private fun LibraryButtons(state: LibraryScreenState, plan: ControlPlan, controls: LibraryControls, modifier: Modifier) {
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(CONTROL_GAP)) {
        // Two rows share their width evenly
        val share = if (plan.rows == 1) Modifier else Modifier.weight(1f)
        ControlButton(
            text = stringResource(R.string.terminal_library_find),
            description = stringResource(R.string.action_search_roms),
            tag = "library_search",
            padding = plan.padding,
            modifier = share,
            onClick = state::openSearch,
        )
        val filterDescription = stringResource(R.string.rom_library_sort_and_filter)
        ControlButton(
            text = stringResource(R.string.rom_library_sort),
            description = filterDescription,
            tag = "library_sort",
            padding = plan.padding,
            modifier = share,
            isMarked = controls.isFiltered,
            onClick = { state.openPanel(LibraryPanel.SORT_FILTER) },
        )
        val viewName = stringResource(controls.viewMode.label())
        ControlButton(
            text = stringResource(R.string.terminal_library_view),
            description = stringResource(R.string.terminal_library_view),
            // Named for the view it opens
            tag = "library_view_${controls.viewMode.other().name.lowercase()}",
            padding = plan.padding,
            modifier = share.semantics { stateDescription = viewName },
            detail = viewName.takeIf { plan.namesView },
            onClick = { controls.onViewModeChange(controls.viewMode.other()) },
        )
        MoreButton(state, plan.padding, share)
    }
}

@Composable
private fun MoreButton(state: LibraryScreenState, padding: Dp, modifier: Modifier) {
    ControlButton(
        text = stringResource(R.string.rom_library_more),
        description = stringResource(R.string.action_more_options),
        tag = "library_more",
        padding = padding,
        modifier = modifier,
        onClick = { state.openPanel(LibraryPanel.MORE) },
    )
}

/** A button as tall as the tabs, whose [padding] can be less than the kit's; [isMarked] puts a small filled square after the text. */
@Composable
private fun ControlButton(
    text: String,
    description: String,
    tag: String,
    padding: Dp,
    modifier: Modifier,
    detail: String? = null,
    isMarked: Boolean = false,
    onClick: () -> Unit,
) {
    val colors = TerminalTheme.colors
    val focus = rememberPixelFocus()
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val focused = focus.showsRing
    val fill = if (focused) colors.rowFill else if (pressed) colors.pressed else Color.Transparent
    val ink = if (focused || pressed) colors.ink else colors.segmentText
    val style = TerminalTheme.typography.mono13.spaced()
    Row(
        modifier
            .testTag(tag)
            .libraryControlFocus(remember { FocusRequester() })
            .then(focus.modifier)
            .controlBox(ControlLook(fill, colors.segmentLine, ink), focused = false, focusColor = colors.ink)
            .then(if (focused) Modifier.terminalBox(border = colors.rowBar, borderWidth = 2.dp) else Modifier)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = onClick)
            .semantics { contentDescription = description }
            .heightIn(min = CONTROL_HEIGHT)
            .padding(horizontal = padding),
        horizontalArrangement = Arrangement.spacedBy(LABEL_GAP, Alignment.CenterHorizontally),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val silent = Modifier.clearAndSetSemantics {}
        TerminalText(text.terminalCaps(), silent, style, ink, maxLines = 1)
        if (detail != null) TerminalText(detail.terminalCaps(), silent, style, colors.ink, maxLines = 1)
        if (isMarked) SelectedMark(Modifier)
    }
}

/** The search field with a button that closes it; [onGoToResults] is for D-pad down, and the keyboard's search key while keys are in use. */
@Composable
private fun LibrarySearchBar(query: String, onQueryChange: (String) -> Unit, focus: LibraryFocus, onGoToResults: () -> Unit, onClose: () -> Unit, modifier: Modifier) {
    LaunchedEffect(Unit) {
        focus.onSearchFieldShown()
    }
    val keyboardController = LocalSoftwareKeyboardController.current
    val inputModeManager = LocalInputModeManager.current
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(CONTROL_GAP)) {
        TerminalSearchField(
            query = query,
            hint = stringResource(R.string.hint_search_roms),
            onQueryChange = onQueryChange,
            onSearch = {
                keyboardController?.hide()
                if (inputModeManager.inputMode == InputMode.Keyboard) onGoToResults()
            },
            modifier = Modifier
                .weight(1f)
                .testTag("library_search_field")
                .libraryControlFocus(focus.searchFocusRequester)
                // The field would take it to move its cursor
                .onPreviewKeyEvent {
                    if (it.key == Key.DirectionDown && it.type == KeyEventType.KeyDown) onGoToResults()
                    it.key == Key.DirectionDown
                },
        )
        ControlButton(
            text = stringResource(R.string.close),
            description = stringResource(R.string.close),
            tag = "library_search_close",
            padding = 10.dp,
            modifier = Modifier,
            onClick = onClose,
        )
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
private fun RomListViewMode.label(): Int = if (this == RomListViewMode.LIST) R.string.rom_list_view_list else R.string.terminal_library_view_art
