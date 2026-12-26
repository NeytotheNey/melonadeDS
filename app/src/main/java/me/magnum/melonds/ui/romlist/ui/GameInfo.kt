package me.magnum.melonds.ui.romlist.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.text.BasicText
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.delay
import me.magnum.melonds.BuildConfig
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.common.component.romlist.drawSliders
import me.magnum.melonds.ui.common.component.romlist.lastPlayedText
import me.magnum.melonds.ui.common.terminal.CellBar
import me.magnum.melonds.ui.common.terminal.PlayButton
import me.magnum.melonds.ui.common.terminal.TERMINAL_ARROW
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.common.terminal.terminalDashedDivider
import me.magnum.melonds.ui.romlist.RomSheetFactValue
import me.magnum.melonds.ui.romlist.SavedSlots
import me.magnum.melonds.ui.romlist.achievementsValue
import kotlin.time.Duration

/** All that the library says about the game it shows large. */
internal class ShownGameInfo(
    val game: ShownGame,
    val metadata: RomLibraryMetadata,
    val isHashUnmatched: Boolean,
    /** What fills the game's bars. */
    val tint: Color,
    val savedSlots: SlotCount,
)

/** The number of a game's saved slots; it is only [Unknown] once looking for it gave nothing. */
internal sealed interface SlotCount {
    data object Loading : SlotCount
    data object Unknown : SlotCount
    data class Known(val slots: SavedSlots) : SlotCount
}

// A selection that moves on sooner reads no folder
private const val SLOTS_DELAY_MS = 250L

/** Counts the saved slots of [rom] once the selection rests on it, and again whenever the library comes back, as after a game. */
@Composable
internal fun rememberSlotCount(rom: Rom, load: suspend (Rom) -> SavedSlots?): State<SlotCount> {
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val count = remember(rom.uri) { mutableStateOf<SlotCount>(SlotCount.Loading) }
    LaunchedEffect(rom.uri, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.RESUMED) {
            delay(SLOTS_DELAY_MS)
            count.value = load(rom)?.let { SlotCount.Known(it) } ?: SlotCount.Unknown
        }
    }
    return count
}

/** The app's name and version, and of the shown game its title, facts and PLAY, with its settings under them beside a picture; it fills the end side of a wide window. */
@Composable
internal fun GameSide(info: ShownGameInfo?, sizes: LibrarySizes, isArt: Boolean, bottomInset: Dp, onDetails: () -> Unit, onPlay: () -> Unit, onSettings: () -> Unit, modifier: Modifier) {
    val typography = TerminalTheme.typography
    val colors = TerminalTheme.colors
    val isNarrow = sizes.side < 320.dp
    val margin = if (isNarrow) 16.dp else 26.dp
    val isLow = sizes.play < 130.dp
    Column(modifier.padding(bottom = bottomInset)) {
        AppTitle(
            style = if (isNarrow || isLow) typography.title else typography.heading,
            modifier = Modifier.fillMaxWidth().padding(start = margin, top = if (isLow) 10.dp else 18.dp, end = margin),
            version = "v" + BuildConfig.VERSION_NAME.substringBefore(' '),
        )
        if (info == null) return@Column
        Column(
            Modifier
                .weight(1f)
                .detailsLink(onDetails)
                .padding(start = margin, top = if (isLow) 10.dp else 40.dp, end = margin, bottom = if (isLow) 10.dp else 26.dp),
        ) {
            val sizes = listOf(TitleSize(typography.headline, 3), TitleSize(typography.heading, 4), TitleSize(typography.title, 4), TitleSize(typography.big(SMALL_TITLE), 6))
            GameTitle(info.game.title, sizes.drop(if (isLow) 2 else if (isNarrow) 1 else 0), Modifier)
            DetailsLabel(Modifier.padding(top = 8.dp))
            GameFacts(info, isFull = !isLow, Modifier.weight(1f).fillMaxWidth())
        }
        LibraryPlayButton(sizes, onPlay, Modifier)
        if (isArt) SettingsRow(margin, onSettings)
    }
}

/** The shown game under the games of a tall window: its title, facts, settings and PLAY under a picture, or one line and PLAY under a list. */
@Composable
internal fun GameFoot(info: ShownGameInfo, status: LibraryStatus, sizes: LibrarySizes, isArt: Boolean, bottomInset: Dp, onDetails: () -> Unit, onPlay: () -> Unit, onSettings: () -> Unit, modifier: Modifier) {
    val typography = TerminalTheme.typography
    val colors = TerminalTheme.colors
    Column(modifier.background(colors.ground)) {
        val area = if (isArt) Modifier.height(sizes.info) else Modifier.topLine(colors.line)
        Column(area.detailsLink(onDetails).padding(start = 18.dp, top = 10.dp, end = 18.dp, bottom = if (isArt) 14.dp else 10.dp)) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                TerminalText(status.text(), Modifier.weight(1f), typography.mono12, colors.dim, maxLines = 1)
                DetailsLabel(Modifier)
            }
            val lines = if (isArt && sizes.info >= 200.dp) 2 else 1
            val titleSizes = listOf(TitleSize(typography.big(40.dp), lines), TitleSize(typography.title, lines), TitleSize(typography.big(SMALL_TITLE), 2))
            GameTitle(info.game.title, titleSizes.drop(if (isArt) 0 else 1), Modifier.padding(top = 6.dp))
            if (isArt) GameFacts(info, isFull = false, Modifier.weight(1f).fillMaxWidth())
        }
        Row(Modifier.padding(bottom = bottomInset)) {
            if (isArt) SettingsBlock(sizes.play, onSettings)
            LibraryPlayButton(sizes, onPlay, Modifier.weight(1f), height = if (isArt) sizes.play else LIST_PLAY_HEIGHT)
        }
    }
}

private val SMALL_TITLE = 20.dp

/** A text style for a title and the lines it may take in it. */
private data class TitleSize(val style: TextStyle, val maxLines: Int)

/** A game's title in the first of [sizes] that shows all of it without breaking a word, else cut off in the last one. */
@Composable
private fun GameTitle(title: String, sizes: List<TitleSize>, modifier: Modifier) {
    val measurer = rememberTextMeasurer()
    BoxWithConstraints(modifier) {
        val width = constraints.maxWidth
        val size = remember(title, sizes, width) {
            sizes.firstOrNull { size ->
                val text = measurer.measure(title, size.style, maxLines = size.maxLines, constraints = Constraints(maxWidth = width))
                !text.hasVisualOverflow && title.split(' ').all { measurer.measure(it, size.style, softWrap = false).size.width <= width }
            } ?: sizes.last()
        }
        TerminalText(title, Modifier.semantics { heading() }, size.style, TerminalTheme.colors.ink, maxLines = size.maxLines)
    }
}

private val LIST_PLAY_HEIGHT = 76.dp
// The letters' size for a button's height, as in the 1280x720 design
private const val PLAY_LETTERS = 1.08f

@Composable
private fun LibraryPlayButton(sizes: LibrarySizes, onPlay: () -> Unit, modifier: Modifier, height: Dp = sizes.play) {
    PlayButton(
        text = stringResource(R.string.play),
        onClick = onPlay,
        // For touch only, as a controller starts the game with A
        modifier = modifier.testTag("library_play_shown").focusProperties { canFocus = false }.fillMaxWidth().height(height),
        size = height * PLAY_LETTERS,
    )
}

private val SETTINGS_ROW_HEIGHT = 48.dp

/** The shown game's settings as a square of [size] beside PLAY. */
@Composable
private fun SettingsBlock(size: Dp, onSettings: () -> Unit) {
    Column(
        Modifier.settingsButton(onSettings, border = TerminalTheme.colors.segmentLine).size(size).padding(horizontal = 6.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        SlidersIcon(33.dp, lineWidth = 3.5.dp)
        SettingsLabel(stringResource(R.string.settings), TerminalTheme.typography.mono12, Modifier)
    }
}

/** The shown game's settings as a row under PLAY, in line with the texts [margin] in. */
@Composable
private fun SettingsRow(margin: Dp, onSettings: () -> Unit) {
    val style = TerminalTheme.typography.mono16
    Row(
        // Its ground hides the panel's own line
        Modifier.settingsButton(onSettings, border = Color.Transparent).startLine(TerminalTheme.colors.line).fillMaxWidth().height(SETTINGS_ROW_HEIGHT).padding(horizontal = margin),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        SlidersIcon(22.dp, lineWidth = 2.5.dp)
        SettingsLabel(stringResource(R.string.pause_menu_game_settings), style, Modifier.weight(1f))
        TerminalText(TERMINAL_ARROW, style = style, color = TerminalTheme.colors.dim, maxLines = 1)
    }
}

/** For touch only, as a controller opens the settings by holding A on the game. */
@Composable
private fun Modifier.settingsButton(onSettings: () -> Unit, border: Color): Modifier {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val label = stringResource(R.string.pause_menu_game_settings)
    return testTag("library_game_settings_shown")
        .focusProperties { canFocus = false }
        .background(colors.ground)
        .terminalBox(if (pressed) colors.pressed else Color.Transparent, border)
        .clickable(interactionSource, indication = null, role = Role.Button, onClick = onSettings)
        .semantics { contentDescription = label }
}

@Composable
private fun SlidersIcon(size: Dp, lineWidth: Dp) {
    val colors = TerminalTheme.colors
    // The accent is too pale for lines on the light ground
    val ink = if (colors.dark) colors.accent else colors.ink
    Spacer(Modifier.size(size).drawBehind { drawSliders(ink, lineWidth) })
}

// How far a label may shrink before it is cut off
private const val LEAST_LABEL_SHARE = 0.6f

@Composable
private fun SettingsLabel(text: String, style: TextStyle, modifier: Modifier) {
    BasicText(
        text.terminalCaps(),
        modifier,
        style.copy(color = TerminalTheme.colors.ink),
        overflow = TextOverflow.Ellipsis,
        maxLines = 1,
        autoSize = TextAutoSize.StepBased(minFontSize = style.fontSize * LEAST_LABEL_SHARE, maxFontSize = style.fontSize),
    )
}

/** Opens the game's details; for touch only, as a controller has SELECT. */
@Composable
private fun Modifier.detailsLink(onDetails: () -> Unit): Modifier {
    return testTag("library_details_open")
        .focusProperties { canFocus = false }
        .clickable(interactionSource = null, indication = null, onClickLabel = stringResource(R.string.terminal_library_details), role = Role.Button, onClick = onDetails)
}

@Composable
private fun DetailsLabel(modifier: Modifier) {
    TerminalText("${stringResource(R.string.terminal_library_details).terminalCaps()} $TERMINAL_ARROW", modifier, TerminalTheme.typography.mono12, TerminalTheme.colors.dim, maxLines = 1)
}

/** The facts at the bottom of the room there is, under a dashed line; the last ones go when it is too low for all. */
@Composable
private fun GameFacts(info: ShownGameInfo, isFull: Boolean, modifier: Modifier) {
    val rom = info.game.rom
    val barColor = if (TerminalTheme.colors.dark) info.tint else TerminalTheme.colors.ink
    Box(modifier, contentAlignment = Alignment.BottomStart) {
        FittingColumn(if (isFull) 12.dp else 7.dp) {
            Spacer(Modifier.fillMaxWidth().height(if (isFull) 8.dp else 6.dp).terminalDashedDivider(TerminalTheme.colors.line))
            if (isFull) Fact(stringResource(R.string.terminal_library_system), stringResource(rom.systemName()).terminalCaps())
            Fact(stringResource(R.string.rom_sheet_fact_last_played), lastPlayedText(rom).terminalCaps())
            if (rom.totalPlayTime > Duration.ZERO) Fact(stringResource(R.string.terminal_library_play_time), playTimeText(rom.totalPlayTime).terminalCaps())
            if (isFull) Fact(stringResource(R.string.rom_sheet_fact_file), rom.fileName)
            val slots = info.savedSlots
            if (slots != SlotCount.Unknown) {
                val known = (slots as? SlotCount.Known)?.slots
                // While they are counted, the line keeps its place without a number
                Fact(stringResource(R.string.terminal_library_save_states), known?.let { countText(it.saved, it.total) }.orEmpty()) {
                    if (isFull) CellBar(known?.saved ?: 0, known?.total ?: SavedSlots.SLOTS, barColor)
                }
            }
            AchievementsFact(achievementsValue(info.metadata, info.isHashUnmatched), barColor)
        }
    }
}

@Composable
private fun AchievementsFact(value: RomSheetFactValue?, barColor: Color) {
    if (value == null) return
    val label = stringResource(R.string.rom_sheet_fact_achievements)
    if (value is RomSheetFactValue.AchievementCount && value.earned != null) {
        Fact(label, countText(value.earned, value.total)) { CellBar(value.earned, value.total, barColor) }
    } else {
        Fact(label, sheetFactValueText(value).terminalCaps())
    }
}

@Composable
private fun countText(count: Int, total: Int): String = stringResource(R.string.terminal_library_count_of, count, total)

/** A dim [label] and its [value], which goes under it where they don't fit on one line, over a [bar] if there is one. */
@Composable
private fun Fact(label: String, value: String, bar: @Composable () -> Unit = {}) {
    val style = TerminalTheme.typography.mono13
    Column(Modifier.fillMaxWidth().semantics(mergeDescendants = true) {}, verticalArrangement = Arrangement.spacedBy(7.dp)) {
        Layout(
            content = {
                TerminalText(label.terminalCaps(), style = style, color = TerminalTheme.colors.dim, maxLines = 1)
                TerminalText(value, style = style, color = TerminalTheme.colors.ink, maxLines = 1)
            },
        ) { measurables, constraints ->
            val (name, text) = measurables.map { it.measure(constraints.copy(minWidth = 0, minHeight = 0)) }
            val width = constraints.maxWidth
            val isOneLine = name.width + FACT_GAP.roundToPx() + text.width <= width
            layout(width, if (isOneLine) maxOf(name.height, text.height) else name.height + text.height) {
                name.placeRelative(0, 0)
                if (isOneLine) text.placeRelative(width - text.width, 0) else text.placeRelative(0, name.height)
            }
        }
        bar()
    }
}

private val FACT_GAP = 12.dp

/** A column of the first items that fit whole, [spacing] apart. */
@Composable
private fun FittingColumn(spacing: Dp, content: @Composable () -> Unit) {
    Layout(content) { measurables, constraints ->
        val gap = spacing.roundToPx()
        val placeables = measurables.map { it.measure(constraints.copy(minHeight = 0)) }
        val shown = fittingCount(placeables.map { it.height }, gap, constraints.maxHeight)
        val height = placeables.take(shown).sumOf { it.height } + gap * (shown - 1).coerceAtLeast(0)
        layout(constraints.maxWidth, height) {
            var y = 0
            placeables.take(shown).forEach {
                it.placeRelative(0, y)
                y += it.height + gap
            }
        }
    }
}

/** How many of the first [heights] fit into [room] with [gap] between them. */
internal fun fittingCount(heights: List<Int>, gap: Int, room: Int): Int {
    var used = 0
    heights.forEachIndexed { index, height ->
        used += height + if (index > 0) gap else 0
        if (used > room) return index
    }
    return heights.size
}

private fun Rom.systemName(): Int = when {
    isDsiWareTitle -> R.string.rom_system_dsiware
    system == RomSystem.GBA -> R.string.rom_match_console_gba
    else -> R.string.rom_match_console_ds
}

@Composable
private fun playTimeText(time: Duration): String {
    val hours = time.inWholeHours.toInt()
    val minutes = (time.inWholeMinutes % 60).toInt()
    return when {
        hours > 0 -> stringResource(R.string.terminal_library_play_time_hours, hours, minutes)
        minutes > 0 -> stringResource(R.string.terminal_library_play_time_minutes, minutes)
        else -> stringResource(R.string.terminal_library_play_time_short)
    }
}
