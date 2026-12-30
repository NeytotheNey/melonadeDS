package me.magnum.melonds.ui.emulator.pause

import android.os.SystemClock
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalViewConfiguration
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.common.terminal.ResumeButton
import me.magnum.melonds.ui.common.terminal.TerminalBoxButton
import me.magnum.melonds.ui.common.terminal.TerminalSegment
import me.magnum.melonds.ui.common.terminal.TerminalSlotCard
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme

internal val TAB_GAP = 10.dp
private val BUTTON_GAP = 8.dp
private val MODE_WIDTH = 104.dp
private val MODE_HEIGHT = 44.dp
private val MODE_GAP = 6.dp
private val THREE_COLUMNS_MIN_WIDTH = 400.dp
private val FOUR_COLUMNS_MIN_WIDTH = 560.dp
private val MIN_PREVIEW_WIDTH = 120.dp

/** The space a tab has before it scrolls, without the part only Resume reaches into. */
internal class TabRoom(val width: Dp, val height: Dp) {
    val isWide get() = width >= THREE_COLUMNS_MIN_WIDTH

    val slotColumns get() = if (width >= FOUR_COLUMNS_MIN_WIDTH) 4 else if (isWide) 3 else 2

    fun cellWidth(columns: Int, gap: Dp = SLOT_GAP): Dp = (width - gap * (columns - 1)) / columns
}

/** Resume over the whole width, and the rest within [modifier]. */
@Composable
internal fun GameTab(state: PauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, layout: PauseMenuLayout, room: TabRoom, modifier: Modifier) {
    val buttons = gameButtons(state, actions)
    val rows = actionRows(buttons.size, room.isWide)
    val buttonRows = buildList {
        var first = 0
        rows.forEach { count ->
            add(buttons.subList(first, first + count))
            first += count
        }
    }
    val density = LocalDensity.current
    val fontScale = density.fontScale
    val labels = buttonRows.map { row -> row.map { fitActionLabel(stringResource(it.text), room.cellWidth(row.size, BUTTON_GAP), fontScale) } }
    val slotGrid = if (layout.sideBySide) quickSlotGrid(room.width, fontScale) else QuickSlotGrid(if (room.isWide) QUICK_STRIP_SIZE else 2, SLOT_GAP)
    val slotWidth = slotGrid.cardWidth(room.width)
    val slotRows = state.quickSlots.chunked(slotGrid.columns).size
    val heights = if (layout.sideBySide) {
        val slotSize = QuickSlotSize(slotWidth, slotLabelHeight(if (slotDateFits(slotWidth, full = false, fontScale)) 1 else 2, fontScale), slotLabelHeight(1, fontScale))
        // A second row of slots scrolls, and shows that it is there
        val firstRowRoom = if (slotRows > 1) room.height - SCROLL_PEEK else room.height
        fitGameTab(firstRowRoom, layout.resumeHeight, labels.map { row -> row.maxOf { it.minHeight } }, slotSize.takeIf { slotRows > 0 })
    } else {
        val above = GameTabHeights(layout.resumeHeight, TAB_GAP, rows.map { BUTTON_HEIGHT }, BUTTON_GAP, 0.dp)
        above.withCard(slotCardHeight(slotWidth, slotRows.coerceAtLeast(1), room.height - above.aboveCards))
    }
    val cardHeight = density.cardHeightInPixels(heights.card, slotRows, heights.partsAboveCards, room.height)
    val resumeScale = heights.resume / layout.resumeHeight
    // Aimed from its letters, so down goes to the first button and not to the middle one
    val resume = rememberMenuItem(PauseMenuState.TAG_RESUME, actions.onResume, aimShare = 0.5f)
    Column(verticalArrangement = Arrangement.spacedBy(heights.gap)) {
        ResumeButton(
            stringResource(R.string.pause_menu_resume),
            resume.onClick,
            resume.modifier.fillMaxWidth().height(heights.resume),
            chip = if (layout.sideBySide) "START" else null,
            focused = resume.focused,
            size = layout.resumeSize * resumeScale,
            cut = layout.resumeCut * resumeScale,
        )
        Column(modifier, verticalArrangement = Arrangement.spacedBy(heights.buttonGap)) {
            buttonRows.forEachIndexed { index, row -> GameButtonRow(row, labels[index], heights.buttons[index]) }
        }
        if (state.quickSlots.isNotEmpty()) {
            val dates = when {
                !heights.showsDates -> SlotDates.NONE
                layout.sideBySide && !slotDateFits(slotWidth, full = true, fontScale) -> SlotDates.BRIEF
                else -> SlotDates.FULL
            }
            QuickSlots(state, actions, screenshots, slotGrid, cardHeight, dates, modifier)
        }
    }
}

private class GameButton(val tag: String, val text: Int, val danger: Boolean = false, val onClick: () -> Unit)

private fun gameButtons(state: PauseMenuState, actions: PauseMenuActions): List<GameButton> {
    val content = state.content
    return buildList {
        if (content.allowsSave) add(GameButton("pause_save_state", R.string.save_state) { state.openStates(SaveStateMode.SAVE, slotTag(SaveStateSlot.QUICK_SAVE_SLOT)) })
        if (content.allowsLoad) add(GameButton("pause_load_state", R.string.load_state) { state.openStates(SaveStateMode.LOAD, newestSlotTag(state.slots)) })
        content.options[PauseEntry.REWIND]?.let { add(GameButton("pause_rewind", R.string.rewind) { actions.onOptionSelected(it) }) }
        content.options[PauseEntry.SWAP_SCREENS]?.let { add(GameButton("pause_swap_screens", it.textResource) { actions.onOptionSelected(it) }) }
        // The same option as Exit on the System tab
        content.options[PauseEntry.EXIT]?.let {
            add(GameButton("pause_game_exit", if (content.isFirmware) R.string.exit else R.string.pause_menu_exit_game, danger = true) { actions.onOptionSelected(it) })
        }
    }
}

@Composable
private fun GameButtonRow(buttons: List<GameButton>, labels: List<ActionLabel>, height: Dp) {
    Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(BUTTON_GAP)) {
        buttons.forEachIndexed { index, button ->
            val item = rememberMenuItem(button.tag, button.onClick)
            PauseActionButton(stringResource(button.text), labels[index].spacing, item.onClick, item.focused, height, item.modifier.weight(1f).fillMaxHeight(), button.danger)
        }
    }
}

/** How much of a quick slot's date there is room for. */
private enum class SlotDates { FULL, BRIEF, NONE }

@Composable
private fun QuickSlots(
    state: PauseMenuState,
    actions: PauseMenuActions,
    screenshots: Map<Int, ImageBitmap>,
    grid: QuickSlotGrid,
    cardHeight: Dp,
    dates: SlotDates,
    modifier: Modifier,
) {
    val rows = state.quickSlots.withIndex().chunked(grid.columns)
    Column(modifier, verticalArrangement = Arrangement.spacedBy(SLOT_GAP)) {
        rows.forEach { row ->
            SlotRow(grid.gap) {
                row.forEach { (index, slot) ->
                    val date = slotDateOrStandIn(state, slot, brief = dates != SlotDates.FULL)
                    // Without room for the date on the card a screen reader still says it
                    val spokenDate = date ?: stringResource(R.string.pixel_slot_empty)
                    val tag = "pause_quick_$index"
                    val item = rememberMenuItem(tag, {
                        when {
                            state.isSlotBusy(slot) -> Unit
                            slot.exists && state.canLoad -> state.useSlot(slot, SaveStateMode.LOAD, tag, actions)
                            else -> state.openStates(SaveStateMode.SAVE, slotTag(slot.slot))
                        }
                    })
                    TerminalSlotCard(
                        name = slotName(slot),
                        date = if (dates == SlotDates.NONE) "" else date,
                        picture = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = item.modifier.weight(1f).height(cardHeight).then(if (dates == SlotDates.NONE) Modifier.semantics { stateDescription = spokenDate } else Modifier),
                        selected = item.focused,
                        fillHeight = true,
                    )
                }
            }
        }
    }
}

@Composable
private fun SlotRow(gap: Dp = SLOT_GAP, content: @Composable RowScope.() -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(gap), content = content)
}

@Composable
internal fun StatesTab(state: PauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, room: TabRoom, modifier: Modifier) {
    val pendingDelete = state.pendingDelete
    if (pendingDelete != null) {
        DeleteConfirm(state, pendingDelete, screenshots, room, modifier)
    } else {
        ModeRow(state, modifier)
        SlotGrid(state, actions, screenshots, room, modifier)
    }
}

@Composable
private fun ModeRow(state: PauseMenuState, modifier: Modifier) {
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(MODE_GAP), verticalAlignment = Alignment.CenterVertically) {
        if (state.content.allowsSave) ModeTab(state, SaveStateMode.SAVE, stringResource(R.string.save), "pause_states_save")
        if (state.content.allowsLoad) ModeTab(state, SaveStateMode.LOAD, stringResource(R.string.pause_menu_load), "pause_states_load")
        val prompt = if (state.mode == SaveStateMode.SAVE) R.string.pause_menu_pick_save_slot else R.string.pause_menu_pick_load_slot
        TerminalText(stringResource(prompt), Modifier.padding(start = 10.dp), TerminalTheme.typography.mono13, TerminalTheme.colors.dim, maxLines = 2)
    }
}

@Composable
private fun ModeTab(state: PauseMenuState, mode: SaveStateMode, text: String, tag: String) {
    val item = rememberMenuItem(tag, { state.mode = mode })
    TerminalSegment(text, state.mode == mode, item.onClick, item.modifier.width(MODE_WIDTH), focused = item.focused)
}

@Composable
private fun SlotGrid(state: PauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, room: TabRoom, modifier: Modifier) {
    val loading = state.mode == SaveStateMode.LOAD
    val columns = room.slotColumns
    val rows = state.slots.chunked(columns)
    val fittedHeight = slotGridCardHeight(room.cellWidth(columns), rows.size, room.height - MODE_HEIGHT - TAB_GAP)
    val cardHeight = LocalDensity.current.cardHeightInPixels(fittedHeight, rows.size, listOf(MODE_HEIGHT, TAB_GAP), room.height)
    Column(modifier, verticalArrangement = Arrangement.spacedBy(SLOT_GAP)) {
        rows.forEach { row ->
            SlotRow {
                row.forEach { slot ->
                    val item = rememberMenuItem(slotTag(slot.slot), { state.useSlot(slot, state.mode, slotTag(slot.slot), actions) })
                    TerminalSlotCard(
                        name = slotName(slot),
                        date = slotDateOrStandIn(state, slot),
                        picture = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = item.modifier.weight(1f).height(cardHeight),
                        selected = item.focused,
                        enabled = !loading || !state.slotsLoaded || slot.exists,
                        fillHeight = true,
                        onLongClickLabel = stringResource(R.string.delete),
                        onLongClick = { state.requestDelete(slot) },
                    )
                }
                // The last row's cards stay as wide as the others
                repeat(columns - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

// Until the slots are listed, a saved-looking card with a blank date line: it claims nothing, and the real card's text lands in the same place
@Composable
private fun slotDateOrStandIn(state: PauseMenuState, slot: SaveStateSlot, brief: Boolean = false): String? {
    val date = slotDate(slot, brief)
    return if (state.slotsLoaded) date else " "
}

@Composable
private fun DeleteConfirm(state: PauseMenuState, slot: SaveStateSlot, screenshots: Map<Int, ImageBitmap>, room: TabRoom, modifier: Modifier) {
    val question = stringResource(R.string.pause_menu_delete_slot_confirm, slotName(slot))
    ConfirmButtons(state, question, stringResource(R.string.delete), onConfirm = { state.confirmDelete(slot) }, onCancel = state::cancelDelete, modifier)
    SlotPreview(slot, screenshots, room, modifier)
}

@Composable
internal fun SlotConfirm(
    state: PauseMenuState,
    question: SlotQuestion,
    actions: PauseMenuActions,
    screenshots: Map<Int, ImageBitmap>,
    room: TabRoom,
    modifier: Modifier,
) {
    val isSave = question.mode == SaveStateMode.SAVE
    val text = stringResource(if (isSave) R.string.pause_menu_overwrite_slot_confirm else R.string.pause_menu_load_slot_confirm, slotName(question.slot))
    val confirm = stringResource(if (isSave) R.string.save else R.string.pause_menu_load)
    ConfirmButtons(state, text, confirm, ignoringDoubleTap { state.confirmSlot(actions) }, onCancel = state::cancelSlot, modifier)
    SlotPreview(question.slot, screenshots, room, modifier)
}

/** The state a question is about, as big as fits under the question's buttons. */
@Composable
private fun SlotPreview(slot: SaveStateSlot, screenshots: Map<Int, ImageBitmap>, room: TabRoom, modifier: Modifier) {
    val fontScale = LocalDensity.current.fontScale
    val cardHeight = room.height - monoHeight(2, 16f, fontScale) - BUTTON_HEIGHT - TAB_GAP * 2
    fun widthFor(labelLines: Int) = minOf(maxOf((cardHeight - slotLabelHeight(labelLines, fontScale)) * 4 / 3, MIN_PREVIEW_WIDTH), room.width)
    val width = widthFor(1).takeIf { slotDateFits(it, full = true, fontScale) } ?: widthFor(2)
    TerminalSlotCard(slotName(slot), slotDate(slot, brief = false), screenshots[slot.slot], onClick = null, modifier.width(width))
}

/** [onConfirm] without the second tap of a double tap, as the button can come up right under the tap that asked. */
@Composable
private fun ignoringDoubleTap(onConfirm: () -> Unit): () -> Unit {
    val doubleTapMillis = LocalViewConfiguration.current.doubleTapTimeoutMillis
    val shownAt = remember { SystemClock.uptimeMillis() }
    return { if (SystemClock.uptimeMillis() - shownAt > doubleTapMillis) onConfirm() }
}

// Its buttons aren't registered for D-pad navigation: the state drives them while it waits for an answer
@Composable
private fun ConfirmButtons(state: PauseMenuState, question: String, confirm: String, onConfirm: () -> Unit, onCancel: () -> Unit, modifier: Modifier) {
    TerminalText(question, modifier, TerminalTheme.typography.mono16, TerminalTheme.colors.ink, maxLines = 3)
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(BUTTON_GAP)) {
        val focused = state.focus.focused
        TerminalBoxButton(
            confirm,
            onClick = onConfirm,
            modifier = Modifier.confirmButton(PauseMenuState.TAG_CONFIRM).weight(1f),
            focused = focused == PauseMenuState.TAG_CONFIRM,
            danger = true,
        )
        TerminalBoxButton(
            stringResource(R.string.cancel),
            onClick = onCancel,
            modifier = Modifier.confirmButton(PauseMenuState.TAG_CONFIRM_CANCEL).weight(1f),
            focused = focused != PauseMenuState.TAG_CONFIRM,
        )
    }
}

private fun Modifier.confirmButton(tag: String) = testTag(tag).focusProperties { canFocus = false }

@Composable
internal fun ToolsTab(state: PauseMenuState, actions: PauseMenuActions, rowHeight: Dp, modifier: Modifier) {
    val multiplayerStep = state.multiplayerStep
    if (multiplayerStep != null) {
        MultiplayerPage(state, multiplayerStep, actions.multiplayer, rowHeight, modifier)
    } else {
        ToolRows(state, actions, rowHeight, modifier)
    }
}

@Composable
private fun ToolRows(state: PauseMenuState, actions: PauseMenuActions, rowHeight: Dp, modifier: Modifier) = Column(modifier) {
    val content = state.content
    content.options[PauseEntry.CHEATS]?.let {
        MenuRow("pause_cheats", R.string.cheats, R.string.pause_menu_cheats_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.MODS]?.let {
        MenuRow("pause_mods", R.string.label_rom_config_mods, R.string.pause_menu_mods_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.ACHIEVEMENTS]?.let {
        MenuRow("pause_achievements", R.string.achievements, R.string.pause_menu_achievements_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    if (PauseEntry.MULTIPLAYER in content.options) {
        MenuRow(PauseMenuState.TAG_MULTIPLAYER, R.string.multiplayer, R.string.multiplayer_summary, rowHeight) { state.openMultiplayer(MultiplayerStep.START) }
    }
    state.isPerformanceOverlayEnabled?.let { enabled ->
        MenuRow("pause_perf_overlay", R.string.performance_overlay, R.string.pause_menu_performance_overlay_summary, rowHeight, enabled) {
            state.isPerformanceOverlayEnabled = !enabled
            actions.onPerformanceOverlayChanged(!enabled)
        }
    }
}

@Composable
internal fun SystemTab(state: PauseMenuState, actions: PauseMenuActions, rowHeight: Dp, modifier: Modifier) {
    if (state.isResetPending) {
        val onConfirm = ignoringDoubleTap { state.confirmReset(actions) }
        ConfirmButtons(state, stringResource(R.string.pause_menu_reset_confirm), stringResource(R.string.reset), onConfirm, onCancel = state::cancelReset, modifier)
    } else {
        SystemRows(state.content, actions, state::requestReset, rowHeight, modifier)
    }
}

@Composable
private fun SystemRows(content: PauseMenuContent, actions: PauseMenuActions, onReset: () -> Unit, rowHeight: Dp, modifier: Modifier) = Column(modifier) {
    content.options[PauseEntry.SETTINGS]?.let {
        MenuRow("pause_settings", R.string.settings, R.string.pause_menu_settings_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.GAME_SETTINGS]?.let {
        MenuRow("pause_game_settings", R.string.pause_menu_game_settings, R.string.pause_menu_game_settings_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    if (PauseEntry.RESET in content.options) {
        MenuRow(PauseMenuState.TAG_RESET, R.string.reset, R.string.pause_menu_reset_summary, rowHeight, onClick = onReset)
    }
    content.options[PauseEntry.EXIT]?.let {
        MenuRow("pause_exit", R.string.exit, R.string.pause_menu_exit_summary, rowHeight) { actions.onOptionSelected(it) }
    }
}

@Composable
internal fun MenuRow(tag: String, title: Int, summary: Int, height: Dp, on: Boolean? = null, onClick: () -> Unit) {
    val item = rememberMenuItem(tag, onClick)
    PauseMenuRow(stringResource(title), stringResource(summary), on, item.onClick, item.focused, height, item.modifier)
}
