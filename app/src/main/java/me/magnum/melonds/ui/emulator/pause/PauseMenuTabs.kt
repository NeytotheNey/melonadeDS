package me.magnum.melonds.ui.emulator.pause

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
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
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
    val slotColumns = if (layout.sideBySide || room.isWide) QUICK_STRIP_SIZE else 2
    val slotRows = (state.quickSlots.size + slotColumns - 1) / slotColumns
    val slotWidth = room.cellWidth(slotColumns)
    val fontScale = LocalDensity.current.fontScale
    val slotLabelFits = slotLabelFits(slotWidth, fontScale)
    val heights = if (layout.sideBySide) {
        val minButtons = buttonRows.map { row -> row.maxOf { minActionHeight(stringResource(it.text), room.cellWidth(row.size, BUTTON_GAP), fontScale) } }
        val minCard = if (slotRows == 0) null else if (slotLabelFits) 77.dp else 90.dp
        fitGameTab(room.height, layout.resumeHeight, minButtons, slotWidth, minCard)
    } else {
        val above = GameTabHeights(layout.resumeHeight, TAB_GAP, rows.map { BUTTON_HEIGHT }, BUTTON_GAP, 0.dp)
        GameTabHeights(above.resume, above.gap, above.buttons, above.buttonGap, slotCardHeight(slotWidth, slotRows.coerceAtLeast(1), room.height - above.aboveCards))
    }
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
            buttonRows.forEachIndexed { index, row -> GameButtonRow(row, heights.buttons[index]) }
        }
        if (state.quickSlots.isNotEmpty()) {
            QuickSlots(state, actions, screenshots, slotColumns, heights.card, briefDates = layout.sideBySide && !slotLabelFits(slotWidth, fontScale, LONG_DATE), modifier)
        }
    }
}

// The characters of a slot's name and of its date, the way they come out longest
private const val LONGEST_SLOT_NAME = 6
private const val BRIEF_DATE = 8
private const val LONG_DATE = 14

/** Whether a slot card [width] wide has its name and a date of [date] characters on one line. */
private fun slotLabelFits(width: Dp, fontScale: Float, date: Int = BRIEF_DATE): Boolean = width - 26.dp >= monoWidth(LONGEST_SLOT_NAME + date, 12f, 0f, fontScale)

private class GameButton(val tag: String, val text: Int, val onClick: () -> Unit)

private fun gameButtons(state: PauseMenuState, actions: PauseMenuActions): List<GameButton> {
    val content = state.content
    return buildList {
        if (content.allowsSave) add(GameButton("pause_save_state", R.string.save_state) { state.openStates(SaveStateMode.SAVE, slotTag(SaveStateSlot.QUICK_SAVE_SLOT)) })
        if (content.allowsLoad) add(GameButton("pause_load_state", R.string.load_state) { state.openStates(SaveStateMode.LOAD, newestSlotTag(state.slots)) })
        content.options[PauseEntry.REWIND]?.let { add(GameButton("pause_rewind", R.string.rewind) { actions.onOptionSelected(it) }) }
        content.options[PauseEntry.SWAP_SCREENS]?.let { add(GameButton("pause_swap_screens", it.textResource) { actions.onOptionSelected(it) }) }
        // The same option as Exit on the System tab
        content.options[PauseEntry.EXIT]?.let {
            add(GameButton("pause_game_exit", if (content.isFirmware) R.string.exit else R.string.pause_menu_exit_game) { actions.onOptionSelected(it) })
        }
    }
}

@Composable
private fun GameButtonRow(buttons: List<GameButton>, height: Dp) {
    Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(BUTTON_GAP)) {
        buttons.forEach { button ->
            val item = rememberMenuItem(button.tag, button.onClick)
            PauseActionButton(stringResource(button.text), item.onClick, item.focused, height, item.modifier.weight(1f).fillMaxHeight())
        }
    }
}

@Composable
private fun QuickSlots(
    state: PauseMenuState,
    actions: PauseMenuActions,
    screenshots: Map<Int, ImageBitmap>,
    columns: Int,
    cardHeight: Dp,
    briefDates: Boolean,
    modifier: Modifier,
) {
    val rows = state.quickSlots.withIndex().chunked(columns)
    Column(modifier, verticalArrangement = Arrangement.spacedBy(SLOT_GAP)) {
        rows.forEach { row ->
            SlotRow {
                row.forEach { (index, slot) ->
                    val item = rememberMenuItem("pause_quick_$index", {
                        when {
                            state.isSlotBusy(slot) -> Unit
                            slot.exists && state.canLoad -> actions.onLoadFromSlot(slot)
                            else -> state.openStates(SaveStateMode.SAVE, slotTag(slot.slot))
                        }
                    })
                    TerminalSlotCard(
                        name = slotName(slot),
                        date = slotDateOrStandIn(state, slot, briefDates),
                        picture = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = item.modifier.weight(1f).height(cardHeight),
                        selected = item.focused,
                        fillHeight = true,
                    )
                }
            }
        }
    }
}

@Composable
private fun SlotRow(content: @Composable RowScope.() -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(SLOT_GAP), content = content)
}

@Composable
internal fun StatesTab(state: PauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, room: TabRoom, modifier: Modifier) {
    val pendingDelete = state.pendingDelete
    if (pendingDelete != null) {
        DeleteConfirm(state, pendingDelete, modifier)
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
    val cardHeight = slotGridCardHeight(room.cellWidth(columns), rows.size, room.height - MODE_HEIGHT - TAB_GAP)
    Column(modifier, verticalArrangement = Arrangement.spacedBy(SLOT_GAP)) {
        rows.forEach { row ->
            SlotRow {
                row.forEach { slot ->
                    val item = rememberMenuItem(slotTag(slot.slot), {
                        when {
                            state.isSlotBusy(slot) -> Unit
                            !loading -> actions.onSaveToSlot(slot)
                            slot.exists -> actions.onLoadFromSlot(slot)
                        }
                    })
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

// Its buttons aren't registered for D-pad navigation: the state drives them while the delete is pending
@Composable
private fun DeleteConfirm(state: PauseMenuState, slot: SaveStateSlot, modifier: Modifier) {
    TerminalText(stringResource(R.string.pause_menu_delete_slot_confirm, slotName(slot)), modifier, TerminalTheme.typography.mono16, TerminalTheme.colors.ink, maxLines = 2)
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(BUTTON_GAP)) {
        val focused = state.focus.focused
        TerminalBoxButton(
            stringResource(R.string.delete),
            onClick = { state.confirmDelete(slot) },
            modifier = Modifier.confirmButton(PauseMenuState.TAG_DELETE_CONFIRM).weight(1f),
            focused = focused == PauseMenuState.TAG_DELETE_CONFIRM,
            danger = true,
        )
        TerminalBoxButton(
            stringResource(R.string.cancel),
            onClick = state::cancelDelete,
            modifier = Modifier.confirmButton(PauseMenuState.TAG_DELETE_CANCEL).weight(1f),
            focused = focused != PauseMenuState.TAG_DELETE_CONFIRM,
        )
    }
}

private fun Modifier.confirmButton(tag: String) = testTag(tag).focusProperties { canFocus = false }

@Composable
internal fun ToolsTab(state: PauseMenuState, actions: PauseMenuActions, rowHeight: Dp, modifier: Modifier) = Column(modifier) {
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
    state.isPerformanceOverlayEnabled?.let { enabled ->
        MenuRow("pause_perf_overlay", R.string.performance_overlay, R.string.pause_menu_performance_overlay_summary, rowHeight, enabled) {
            state.isPerformanceOverlayEnabled = !enabled
            actions.onPerformanceOverlayChanged(!enabled)
        }
    }
}

@Composable
internal fun SystemTab(state: PauseMenuState, actions: PauseMenuActions, rowHeight: Dp, modifier: Modifier) = Column(modifier) {
    val content = state.content
    content.options[PauseEntry.SETTINGS]?.let {
        MenuRow("pause_settings", R.string.settings, R.string.pause_menu_settings_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.GAME_SETTINGS]?.let {
        MenuRow("pause_game_settings", R.string.pause_menu_game_settings, R.string.pause_menu_game_settings_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.RESET]?.let {
        MenuRow("pause_reset", R.string.reset, R.string.pause_menu_reset_summary, rowHeight) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.EXIT]?.let {
        MenuRow("pause_exit", R.string.exit, R.string.pause_menu_exit_summary, rowHeight) { actions.onOptionSelected(it) }
    }
}

@Composable
private fun MenuRow(tag: String, title: Int, summary: Int, height: Dp, on: Boolean? = null, onClick: () -> Unit) {
    val item = rememberMenuItem(tag, onClick)
    PauseMenuRow(stringResource(title), stringResource(summary), on, item.onClick, item.focused, height, item.modifier)
}
