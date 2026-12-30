package me.magnum.melonds.ui.romlist.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.focusGroup
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.tappableElement
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.isTraversalGroup
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.traversalIndex
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpRect
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.ui.common.component.romlist.LocalLibraryFocus
import me.magnum.melonds.ui.common.terminal.TerminalHint
import me.magnum.melonds.ui.common.terminal.TerminalHints
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalKeysInUse
import me.magnum.melonds.ui.common.terminal.terminalShowsKeyHints
import me.magnum.melonds.ui.romlist.RomLibraryFilter
import me.magnum.melonds.ui.romlist.libraryOrderLabel

private val WIDE_TOP = 16.dp
private val ONE_ROW_TOP = 12.dp
private val TALL_TOP = 12.dp
private val TITLE_HEIGHT = 42.dp
private val TITLE_GAP = 12.dp
private val BAR_HEIGHT = 34.dp
private val LIST_GAP = 14.dp

/** The filter if there is one, and the order. */
@Composable
internal fun libraryStatus(sortingMode: SortingMode, sortingOrder: SortingOrder, filter: RomLibraryFilter): String {
    return listOfNotNull(
        if (filter != RomLibraryFilter.ALL) stringResource(filter.label()) else null,
        stringResource(libraryOrderLabel(sortingMode, sortingOrder).label()),
    ).joinToString(" · ")
}

/** The room that the games have: [padding] keeps them clear of the controls and the system's bars; a picture has the moving name in a column [name] wide after [barStart], what a bar at the start takes, 0 for none, and its cover from [coverStart] on, and in a wide window its backdrop fills all of that [window], in px, so that it goes on under the details. */
internal class ContentRoom(val sizes: LibrarySizes, val padding: PaddingValues, val name: Dp = 0.dp, val barStart: Dp = 0.dp, val coverStart: Dp = 0.dp, val window: Size? = null)

/** The place of the shown game in its tab and its [title], null while there is no game, and the library's order; only what draws the first two recomposes with the selection. */
internal class LibraryStatus(val order: String?, val position: @Composable () -> String?, val title: @Composable () -> String?) {
    @Composable
    fun text(): String = listOfNotNull(position(), order?.terminalCaps()).joinToString(" · ")
}

/** The controls, the details of the shown game and the hints around [content]; [hasShownGame] says whether the [details] have a game, without which a tall window leaves them out; [onLowWindowChange] tells of [isLowWindow], and [backdrop] gives the shown game's blurred cover if there is one. */
@Composable
internal fun LibraryFrame(
    state: LibraryScreenState,
    hasLibrary: Boolean,
    hasShownGame: Boolean,
    controls: LibraryControls,
    status: LibraryStatus,
    onLowWindowChange: (Boolean) -> Unit,
    backdrop: @Composable () -> Painter?,
    details: @Composable (sizes: LibrarySizes, bottomInset: Dp, modifier: Modifier) -> Unit,
    content: @Composable (Modifier, ContentRoom) -> Unit,
) {
    val closeSearch = {
        state.closeSearch()
        controls.onSearchQueryChange(null)
    }
    BackHandler(state.isSearchActive, closeSearch)

    CompositionLocalProvider(LocalLibraryFocus provides state.focus) {
        BoxWithConstraints(
            Modifier
                .fillMaxSize()
                .then(if (state.isCovered) Modifier.clearAndSetSemantics { } else Modifier)
                .focusProperties { onEnter = { if (state.isCovered) cancelFocusChange() } }
                .focusGroup(),
        ) {
            val isLow = isLowWindow(maxWidth, maxHeight)
            LaunchedEffect(isLow) { onLowWindowChange(isLow) }
            val insets = libraryInsets()
            val isGrid = hasLibrary && controls.viewMode == RomListViewMode.TILES
            val sizesWithSide = librarySizes(maxWidth, maxHeight - insets.top - insets.bottom)
            val sizes = if (isGrid) sizesWithSide.copy(side = 0.dp) else sizesWithSide
            val isArt = hasLibrary && controls.viewMode == RomListViewMode.GRID
            val gamesEnd = maxWidth - sizes.side - insets.end
            val pictureHeight = maxHeight - sizes.strip - insets.bottom - if (sizes.isWide) BAR_HEIGHT else sizes.info + sizes.play
            val name = if (isArt) nameWidth(sizes.isWide, gamesEnd - insets.start, pictureHeight) else 0.dp
            val labels = rememberControlLabels(controls.tabCounts)
            val wantsSteps = terminalShowsKeyHints()
            val controlsEnd = gamesEnd - sizes.margin
            val rowStart = oneRowStart(insets.barStart, insets.start, sizes.margin, controlsEnd, insets.top + ONE_ROW_TOP, cutouts(maxWidth, maxHeight))
            val oneRow = if (sizes.isWide) planOneRow(controlsEnd - rowStart, leastRoom = controlsEnd - rowStart - (sizesWithSide.side - sizes.side), name, labels, state.isSearchActive, wantsSteps) else null
            // The name takes no notice of a cutout, so it can reach less far than what keeps clear of that
            val plan = oneRow ?: planControls(controlsEnd - insets.barStart, name, margin = insets.start - insets.barStart + sizes.margin, labels, fillsRoom = !sizes.isWide, wantsSteps)
            val besideName = maxOf(insets.barStart + plan.name, insets.start + sizes.margin)
            val top = insets.top + headerTop(sizes, plan) + if (sizes.isWide) 0.dp else TITLE_HEIGHT + TITLE_GAP
            // The keyboard would hide the parts under a list, which needs their room
            val hasFoot = if (sizes.isWide) isArt || insets.keyboard == 0.dp else hasLibrary && hasShownGame && (isArt || insets.keyboard == 0.dp)
            val window = if (sizes.isWide && isArt) Size(constraints.maxWidth.toFloat(), constraints.maxHeight.toFloat()) else null
            val room = ContentRoom(
                sizes = sizes,
                padding = PaddingValues(start = insets.start, top = top + if (hasLibrary && !plan.isOneRow) CONTROLS_HEIGHT else CONTROL_HEIGHT, end = insets.endFor(sizes), bottom = if (hasFoot) 0.dp else maxOf(insets.keyboard, insets.bottom)),
                name = plan.name,
                barStart = insets.barStart,
                coverStart = besideName,
                window = window,
            )
            val header = @Composable {
                LibraryHeader(sizes, insets, plan, start = if (plan.isOneRow) rowStart else besideName) { LibraryControlRows(state, plan, hasLibrary, controls, closeSearch, Modifier.fillMaxWidth()) }
            }
            if (sizes.isWide) {
                Row(Modifier.fillMaxSize()) {
                    Column(Modifier.weight(1f)) {
                        GamesArea(Modifier.weight(1f), isArt, room, insets.statusBar, header, content)
                        if (hasFoot) LibraryBar(state, hasLibrary, status, sizes, insets)
                    }
                    if (sizes.hasSide) {
                        val line = TerminalTheme.colors.line
                        Box(Modifier.fillMaxHeight().width(sizes.side + insets.end)) {
                            if (window != null) SideBackdrop(backdrop, window, Modifier.fillMaxSize())
                            // The settings under a picture's PLAY go down to the edge where a bar takes no taps
                            details(sizes, if (isArt) insets.tappableBottom else insets.bottom, Modifier.fillMaxSize().startLine(line).padding(top = insets.top, end = insets.end))
                        }
                    }
                }
            } else {
                Column(Modifier.fillMaxSize()) {
                    GamesArea(Modifier.weight(1f), isArt, room, insets.statusBar, header, content)
                    if (hasFoot) {
                        details(sizes, insets.bottom, Modifier.fillMaxWidth().padding(start = insets.start, end = insets.end))
                    }
                }
            }
        }
    }
}

private const val SIDE_GROUND_ALPHA = 0.7f

/** The part of the [backdrop] under the details of a wide window, whose ground lets a little of it through; only this recomposes with the selection. */
@Composable
private fun SideBackdrop(backdrop: @Composable () -> Painter?, window: Size, modifier: Modifier) {
    val picture = backdrop() ?: return
    val ground = TerminalTheme.colors.ground
    Spacer(modifier.backdrop(picture, ground, window, isAtEnd = true).drawBehind { drawRect(ground, alpha = SIDE_GROUND_ALPHA) })
}

/** What the system's bars and cutouts take from each side, and [barStart] and [statusBar] the bars alone; [tappableBottom] leaves out a bar that takes no taps, as with gesture navigation; [keyboard] is the height of the on-screen keyboard, 0 without one. */
private class LibraryInsets(val barStart: Dp, val statusBar: Dp, val start: Dp, val top: Dp, val end: Dp, val bottom: Dp, val tappableBottom: Dp, val keyboard: Dp) {
    // The details beside the games are at the end
    fun endFor(sizes: LibrarySizes) = if (sizes.hasSide) 0.dp else end
}

@Composable
private fun libraryInsets(): LibraryInsets {
    val bars = WindowInsets.systemBars.union(WindowInsets.displayCutout).asPaddingValues()
    val density = LocalDensity.current
    val layoutDirection = LocalLayoutDirection.current
    val keyboard = WindowInsets.ime.getBottom(density).takeIf { it > WindowInsets.navigationBars.getBottom(density) } ?: 0
    return LibraryInsets(
        barStart = WindowInsets.systemBars.asPaddingValues().calculateStartPadding(layoutDirection),
        statusBar = WindowInsets.statusBars.asPaddingValues().calculateTopPadding(),
        start = bars.calculateStartPadding(layoutDirection),
        top = bars.calculateTopPadding(),
        end = bars.calculateEndPadding(layoutDirection),
        bottom = bars.calculateBottomPadding(),
        tappableBottom = WindowInsets.tappableElement.union(WindowInsets.displayCutout).asPaddingValues().calculateBottomPadding(),
        keyboard = with(density) { keyboard.toDp() },
    )
}

/** The bounds of the display's cutouts, measured from the start of a window of [width] and [height]; to be read where the insets are, as only a change of those tells of new ones. */
@Composable
private fun cutouts(width: Dp, height: Dp): List<DpRect> {
    val cutout = LocalView.current.rootWindowInsets?.displayCutout
    val layoutDirection = LocalLayoutDirection.current
    val isRtl = layoutDirection == LayoutDirection.Rtl
    return with(LocalDensity.current) {
        val bounds = cutout?.boundingRects.orEmpty().map { DpRect(if (isRtl) width - it.right.toDp() else it.left.toDp(), it.top.toDp(), if (isRtl) width - it.left.toDp() else it.right.toDp(), it.bottom.toDp()) }
        val boundsInset = (if (isRtl) cutout?.safeInsetRight else cutout?.safeInsetLeft) ?: 0
        val inset = if (isRtl) WindowInsets.displayCutout.getRight(this, layoutDirection) else WindowInsets.displayCutout.getLeft(this, layoutDirection)
        trustedCutouts(bounds, boundsInset.toDp(), inset.toDp(), height)
    }
}

/** The games with the [header] over them: a picture goes on behind it, and a list starts below it. */
@Composable
private fun GamesArea(modifier: Modifier, isArt: Boolean, room: ContentRoom, statusBar: Dp, header: @Composable () -> Unit, content: @Composable (Modifier, ContentRoom) -> Unit) {
    Box(modifier.fillMaxWidth()) {
        if (isArt) {
            content(Modifier.fillMaxSize(), room)
            if (statusBar > 0.dp) StatusBarScrim(statusBar)
        } else {
            Column(Modifier.fillMaxSize()) {
                val start = room.padding.calculateStartPadding(LocalLayoutDirection.current) + room.sizes.margin
                val end = room.padding.calculateEndPadding(LocalLayoutDirection.current) + room.sizes.margin
                Spacer(Modifier.height(room.padding.calculateTopPadding() + LIST_GAP))
                Spacer(Modifier.padding(start = start, end = end).fillMaxWidth().height(1.dp).topLine(TerminalTheme.colors.line))
                val listRoom = ContentRoom(room.sizes, PaddingValues(start = start, end = end, bottom = room.padding.calculateBottomPadding()))
                content(Modifier.weight(1f).fillMaxWidth(), listRoom)
            }
        }
        header()
    }
}

private val SCRIM_FADE = 16.dp

/** Keeps the clock and icons in the [statusBar] apart from the name's filled letters, and fades out just under it. */
@Composable
private fun StatusBarScrim(statusBar: Dp) {
    val ground = TerminalTheme.colors.ground
    val height = statusBar + SCRIM_FADE
    // Nearly as strong down to the end of the bar's text as at the top
    val scrim = Brush.verticalGradient(0f to ground.copy(alpha = 0.85f), statusBar * 0.7f / height to ground.copy(alpha = 0.75f), 1f to ground.copy(alpha = 0f))
    Spacer(Modifier.fillMaxWidth().height(height).background(scrim))
}

private fun headerTop(sizes: LibrarySizes, plan: ControlPlan): Dp = if (!sizes.isWide) TALL_TOP else if (plan.isOneRow) ONE_ROW_TOP else WIDE_TOP

/** The app's name, in a tall window, over the [controls]. */
@Composable
private fun LibraryHeader(sizes: LibrarySizes, insets: LibraryInsets, plan: ControlPlan, start: Dp, controls: @Composable () -> Unit) {
    Column(
        Modifier
            // Read before the picture it lies on
            .semantics {
                isTraversalGroup = true
                traversalIndex = -1f
            }
            .fillMaxWidth()
            .padding(start = start, top = insets.top + headerTop(sizes, plan), end = insets.endFor(sizes) + sizes.margin),
    ) {
        if (!sizes.isWide) {
            Box(Modifier.height(TITLE_HEIGHT), contentAlignment = Alignment.CenterStart) { AppTitle(TerminalTheme.typography.heading) }
            Spacer(Modifier.height(TITLE_GAP))
        }
        controls()
    }
}

/** The line under the games of a wide window: where the shown game is in its tab, then its title where no details show that, and the hints for the controller, or without one the order. */
@Composable
private fun LibraryBar(state: LibraryScreenState, hasLibrary: Boolean, status: LibraryStatus, sizes: LibrarySizes, insets: LibraryInsets) {
    val colors = TerminalTheme.colors
    val showsHints = terminalShowsKeyHints()
    Row(
        Modifier
            .fillMaxWidth()
            .background(colors.ground)
            .topLine(colors.line)
            .padding(start = insets.start + sizes.margin, end = insets.endFor(sizes) + sizes.margin, bottom = insets.bottom)
            .heightIn(min = BAR_HEIGHT)
            .padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val position = status.position()
        val text = if (showsHints) position.orEmpty() else status.text()
        TerminalText(text, Modifier.padding(end = 16.dp), TerminalTheme.typography.mono12, colors.dim, maxLines = 1)
        val keysInUse = terminalKeysInUse()
        val playsGame = position != null && if (keysInUse) state.focus.playsGame else hasLibrary && state.playsWithoutFocus
        val hints = if (!showsHints) emptyList() else if (state.panel == LibraryPanel.MORE) menuHints() else libraryHints(hasLibrary, playsGame, canSelect = keysInUse)
        if (!sizes.hasSide) TitleAndHints(status.title().orEmpty(), hints, Modifier.weight(1f)) else if (showsHints) BarHints(hints, Modifier.weight(1f))
    }
}

private const val HOLD_KEY = "HOLD A"
private const val TABS_KEYS = "L R"
private const val MORE_KEY = "START"

// Those that a line without room for all hints does without first, as the header has buttons for the last two
private val SPARE_KEYS = listOf(HOLD_KEY, TABS_KEYS, MORE_KEY)
private val MIN_TITLE_WIDTH = 120.dp

/** The [title] and the [hints] in one line, with as many hints as leave the title [MIN_TITLE_WIDTH], so that they stay the same from game to game. */
@Composable
private fun TitleAndHints(title: String, hints: List<TerminalHint>, modifier: Modifier) {
    val color = TerminalTheme.colors.rowTitle
    val choices = remember(hints) { List(SPARE_KEYS.size + 1) { spared -> hints.filter { it.key !in SPARE_KEYS.take(spared) } } }
    Layout(
        contents = listOf<@Composable () -> Unit>({ TerminalText(title, Modifier.padding(end = 16.dp), TerminalTheme.typography.mono12, color, maxLines = 1) }) +
            choices.map { choice -> { TerminalHints(choice, visible = true, rule = false) } },
        modifier = modifier,
    ) { contents, constraints ->
        val room = (constraints.maxWidth - MIN_TITLE_WIDTH.roundToPx()).coerceAtLeast(0)
        val rows = contents.drop(1).map { it.first() }
        val row = rows.firstOrNull { it.maxIntrinsicWidth(Constraints.Infinity) <= room } ?: rows.last()
        val shownHints = row.measure(Constraints(maxWidth = minOf(row.maxIntrinsicWidth(Constraints.Infinity), room)))
        val shownTitle = contents.first().first().measure(Constraints(maxWidth = constraints.maxWidth - shownHints.width))
        val height = maxOf(shownTitle.height, shownHints.height)
        layout(constraints.maxWidth, height) {
            shownTitle.placeRelative(0, (height - shownTitle.height) / 2)
            shownHints.placeRelative(constraints.maxWidth - shownHints.width, (height - shownHints.height) / 2)
        }
    }
}

/** The [hints], without the one for [HOLD_KEY] where it would make them take another line. */
@Composable
private fun BarHints(hints: List<TerminalHint>, modifier: Modifier) {
    Layout(
        contents = listOf(
            { TerminalHints(hints, visible = true, rule = false) },
            { TerminalHints(hints.filter { it.key != HOLD_KEY }, visible = true, rule = false) },
        ),
        modifier = modifier,
    ) { (all, fewer), constraints ->
        val allHints = all.first().measure(constraints)
        val fewerHints = fewer.first().measure(constraints)
        val shown = if (allHints.height <= fewerHints.height) allHints else fewerHints
        layout(shown.width, shown.height) { shown.place(0, 0) }
    }
}

/** The controller buttons of a page or a menu that is open over the games. */
@Composable
internal fun menuHints(): List<TerminalHint> = listOf(TerminalHint("A", stringResource(R.string.pixel_hint_select)), TerminalHint("B", stringResource(R.string.pixel_hint_back)))

/** The library's controller buttons; only A and START do anything without [hasGames], and A [playsGame], else selects a control if it [canSelect], as it can't after a touch. */
@Composable
private fun libraryHints(hasGames: Boolean, playsGame: Boolean, canSelect: Boolean): List<TerminalHint> {
    val select = TerminalHint("A", stringResource(if (playsGame) R.string.play else R.string.pixel_hint_select), shown = playsGame || canSelect)
    val more = TerminalHint(MORE_KEY, stringResource(R.string.rom_library_more))
    if (!hasGames) return listOf(select, more)
    return listOf(
        select,
        TerminalHint(HOLD_KEY, stringResource(R.string.settings), shown = playsGame),
        TerminalHint("X", stringResource(R.string.rom_library_hint_search)),
        TerminalHint("Y", stringResource(R.string.rom_library_sort)),
        TerminalHint(TABS_KEYS, stringResource(R.string.rom_library_hint_system)),
        TerminalHint("SELECT", stringResource(R.string.terminal_library_details)),
        more,
    )
}

/** Keeps left and right inside a row of controls: D-pad goes by bounds, so at the row's ends they would find something above or below it. */
@Composable
internal fun FocusRow(upFocusRequester: FocusRequester? = null, downFocusRequester: FocusRequester? = null, content: @Composable () -> Unit) {
    Box(
        Modifier
            .focusProperties {
                onExit = {
                    when (requestedFocusDirection) {
                        FocusDirection.Left, FocusDirection.Right -> cancelFocusChange()
                        FocusDirection.Up -> upFocusRequester?.requestFocus()
                        FocusDirection.Down -> downFocusRequester?.requestFocus()
                        else -> {}
                    }
                }
            }
            .focusGroup(),
    ) {
        content()
    }
}

/** A line along the top edge, over the backgrounds before it and under the content. */
internal fun Modifier.topLine(color: Color): Modifier = drawBehind { drawRect(color, size = Size(size.width, linePx())) }

/** A line along the start edge, like [topLine]. */
internal fun Modifier.startLine(color: Color): Modifier = drawBehind {
    val line = linePx()
    drawRect(color, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - line else 0f, 0f), Size(line, size.height))
}
