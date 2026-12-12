package me.magnum.melonds.ui.emulator.pause

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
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
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.semantics.toggleableState
import androidx.compose.ui.state.ToggleableState
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelSlotCard
import me.magnum.melonds.ui.common.pixel.PixelSwitch
import me.magnum.melonds.ui.common.pixel.PixelTab
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelFocusOutline
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons

// Sizes in cells; a tile's height takes in its focus margin, outline and lip, 8 cells in all
private const val ROW_GAP = 4
private const val GRID_BUTTON_HEIGHT = 28
private const val RESUME_WIDTH = 100
private const val NARROW_RESUME_HEIGHT = 30
private const val QUICK_SLOT_HEIGHT = 30
private const val SLOT_HEIGHT = 34
private const val LIST_ROW_HEIGHT = 32
private const val MODE_TAB_WIDTH = 48
private const val MODE_ROW_HEIGHT = 20

@Composable
internal fun GameTab(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    val content = state.content
    val buttons = gameButtons(state, actions)
    val rows = buttons.chunked(2)
    if (wide) {
        val gridRows = maxOf(rows.size, 2)
        val buttonCells = pixelTileCells(GRID_BUTTON_HEIGHT, PixelTheme.typography.body)
        Row(Modifier.fillMaxWidth().height(cellsDp(gridRows * buttonCells + (gridRows - 1) * ROW_GAP)), horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP + 2))) {
            ResumeButton(actions, Modifier.width(cellsDp(RESUME_WIDTH)).fillMaxHeight())
            GameButtonGrid(rows, Modifier.weight(1f))
        }
    } else {
        ResumeButton(actions, Modifier.fillMaxWidth().height(cellsDp(pixelTileCells(NARROW_RESUME_HEIGHT, PixelTheme.typography.big))))
        GameButtonGrid(rows, Modifier.fillMaxWidth())
    }
    if (state.quickSlots.isNotEmpty()) {
        QuickSlots(state, actions, screenshots, wide)
    }
}

private class GameButton(val tag: String, val icon: PixelIcon, val text: Int, val onClick: () -> Unit)

private fun gameButtons(state: PixelPauseMenuState, actions: PauseMenuActions): List<GameButton> {
    val content = state.content
    return buildList {
        if (state.content.allowsSave) add(GameButton("pause_save_state", PixelIcons.QUICK_SAVE, R.string.save_state) { state.openStates(SaveStateMode.SAVE, slotTag(SaveStateSlot.QUICK_SAVE_SLOT)) })
        if (state.content.allowsLoad) add(GameButton("pause_load_state", PixelIcons.QUICK_LOAD, R.string.load_state) { state.openStates(SaveStateMode.LOAD, newestSlotTag(state.slots)) })
        content.options[PauseEntry.REWIND]?.let { add(GameButton("pause_rewind", PixelIcons.REWIND, R.string.rewind) { actions.onOptionSelected(it) }) }
        content.options[PauseEntry.SWAP_SCREENS]?.let { add(GameButton("pause_swap_screens", PixelIcons.SWAP_SCREENS, R.string.swap_screens) { actions.onOptionSelected(it) }) }
    }
}

@Composable
private fun ResumeButton(actions: PauseMenuActions, modifier: Modifier) {
    val item = rememberMenuItem(PixelPauseMenuState.TAG_RESUME, actions.onResume)
    PixelButton(onClick = item.onClick, modifier = item.modifier.then(modifier), colors = PixelButtonColors.RESUME, focused = item.focused) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(7))) {
            PixelIconImage(PixelIcons.PLAY)
            PixelText(stringResource(R.string.pause_menu_resume), style = PixelTheme.typography.big, maxLines = 1)
        }
    }
}

@Composable
private fun GameButtonGrid(rows: List<List<GameButton>>, modifier: Modifier) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP))) {
        rows.forEach { row ->
            Row(Modifier.fillMaxWidth().height(cellsDp(pixelTileCells(GRID_BUTTON_HEIGHT, PixelTheme.typography.body))), horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP + 2))) {
                row.forEach { button ->
                    val item = rememberMenuItem(button.tag, button.onClick)
                    PixelButton(onClick = item.onClick, modifier = item.modifier.weight(1f).fillMaxHeight(), focused = item.focused, contentAlignment = Alignment.CenterStart) {
                        IconLabel(button.icon, stringResource(button.text))
                    }
                }
                if (row.size == 1) {
                    Spacer(Modifier.weight(1f))
                }
            }
        }
    }
}

@Composable
private fun IconLabel(icon: PixelIcon, text: String) {
    Row(Modifier.padding(horizontal = cellsDp(5)), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(5))) {
        PixelIconImage(icon)
        PixelText(text, maxLines = 1)
    }
}

@Composable
private fun QuickSlots(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    val content = state.content
    PixelText(stringResource(R.string.pause_menu_quick_slots), style = PixelTheme.typography.caps, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
    val perRow = if (wide) state.quickSlots.size else 2
    state.quickSlots.withIndex().chunked(perRow).forEach { row ->
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP + 2))) {
            row.forEach { (index, slot) ->
                val onClick = {
                    if (state.isSlotBusy(slot)) {
                        Unit
                    } else if (slot.exists && state.canLoad) {
                        actions.onLoadFromSlot(slot)
                    } else {
                        state.openStates(SaveStateMode.SAVE, slotTag(slot.slot))
                    }
                }
                val item = rememberMenuItem("pause_quick_$index", onClick)
                val quickModifier = item.modifier.weight(1f).height(cellsDp(pixelTileCells(QUICK_SLOT_HEIGHT, PixelTheme.typography.body, PixelTheme.typography.small)))
                if (!state.slotsLoaded) {
                    SlotStandIn(slotName(slot), quickModifier, item.focused)
                } else {
                    PixelSlotCard(
                        name = slotName(slot),
                        date = slotDate(slot),
                        screenshot = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = quickModifier,
                        focused = item.focused,
                        compact = true,
                    )
                }
            }
        }
    }
}

@Composable
internal fun StatesTab(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    val pendingDelete = state.pendingDelete
    if (pendingDelete != null) {
        DeleteConfirm(state, pendingDelete)
    } else {
        SlotGrid(state, actions, screenshots, wide)
    }
}

@Composable
private fun SlotGrid(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    Row(Modifier.height(cellsDp(pixelTileCells(MODE_ROW_HEIGHT, PixelTheme.typography.body))), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(5))) {
        if (state.content.allowsSave) ModeTab(state, SaveStateMode.SAVE, stringResource(R.string.save), "pause_states_save")
        if (state.content.allowsLoad) ModeTab(state, SaveStateMode.LOAD, stringResource(R.string.pause_menu_load), "pause_states_load")
        val prompt = if (state.mode == SaveStateMode.SAVE) R.string.pause_menu_pick_save_slot else R.string.pause_menu_pick_load_slot
        PixelText(stringResource(prompt), style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
    }
    val loading = state.mode == SaveStateMode.LOAD
    state.slots.chunked(if (wide) 3 else 2).forEach { row ->
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP + 2))) {
            row.forEach { slot ->
                val onClick = {
                    if (state.isSlotBusy(slot)) {
                        Unit
                    } else if (!loading) {
                        actions.onSaveToSlot(slot)
                    } else if (slot.exists) {
                        actions.onLoadFromSlot(slot)
                    }
                }
                val item = rememberMenuItem(slotTag(slot.slot), onClick)
                val slotModifier = item.modifier.weight(1f).height(cellsDp(pixelTileCells(SLOT_HEIGHT, PixelTheme.typography.body, PixelTheme.typography.small)))
                if (!state.slotsLoaded) {
                    SlotStandIn(slotName(slot), slotModifier, item.focused)
                } else {
                    PixelSlotCard(
                        name = slotName(slot),
                        date = slotDate(slot),
                        screenshot = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = slotModifier,
                        focused = item.focused,
                        faded = loading && !slot.exists,
                        onLongClick = { state.requestDelete(slot) },
                    )
                }
            }
        }
    }
}

// Until the slots are listed: just the slot's name where its card goes, so the first frame claims nothing about what's saved
@Composable
private fun SlotStandIn(name: String, modifier: Modifier, focused: Boolean) {
    val palette = PixelTheme.palette
    Box(modifier.pixelFocusOutline(focused, palette.focus), contentAlignment = Alignment.Center) {
        PixelText(name, ink = PixelInk(palette.muted, null), maxLines = 1)
    }
}

// Its buttons aren't registered for D-pad navigation: the state drives them while the delete is pending
@Composable
private fun DeleteConfirm(state: PixelPauseMenuState, slot: SaveStateSlot) {
    PixelText(stringResource(R.string.pause_menu_delete_slot_confirm, slotName(slot)), style = PixelTheme.typography.label, maxLines = 1)
    Row(Modifier.fillMaxWidth().height(cellsDp(pixelTileCells(GRID_BUTTON_HEIGHT, PixelTheme.typography.body))), horizontalArrangement = Arrangement.spacedBy(cellsDp(ROW_GAP + 2))) {
        val focused = state.focus.focused
        PixelButton(
            onClick = { state.confirmDelete(slot) },
            modifier = Modifier.confirmButton(PixelPauseMenuState.TAG_DELETE_CONFIRM).weight(1f).fillMaxHeight(),
            focused = focused == PixelPauseMenuState.TAG_DELETE_CONFIRM,
        ) {
            PixelText(stringResource(R.string.delete), ink = PixelInk(PixelTheme.palette.danger, LocalPixelInk.current.shadow), maxLines = 1)
        }
        PixelButton(
            onClick = state::cancelDelete,
            modifier = Modifier.confirmButton(PixelPauseMenuState.TAG_DELETE_CANCEL).weight(1f).fillMaxHeight(),
            focused = focused != PixelPauseMenuState.TAG_DELETE_CONFIRM,
        ) {
            PixelText(stringResource(R.string.cancel), maxLines = 1)
        }
    }
}

private fun Modifier.confirmButton(tag: String) = testTag(tag).focusProperties { canFocus = false }

@Composable
private fun ModeTab(state: PixelPauseMenuState, mode: SaveStateMode, text: String, tag: String) {
    val item = rememberMenuItem(tag, { state.mode = mode })
    PixelTab(text, selected = state.mode == mode, onClick = item.onClick, modifier = item.modifier.width(cellsDp(MODE_TAB_WIDTH)).fillMaxHeight(), focused = item.focused)
}

@Composable
internal fun ToolsTab(state: PixelPauseMenuState, actions: PauseMenuActions) {
    val content = state.content
    content.options[PauseEntry.CHEATS]?.let {
        MenuRow("pause_cheats", PixelIcons.CHEATS, stringResource(R.string.cheats), stringResource(R.string.pause_menu_cheats_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.MODS]?.let {
        MenuRow("pause_mods", PixelIcons.MODS, stringResource(R.string.label_rom_config_mods), stringResource(R.string.pause_menu_mods_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.ACHIEVEMENTS]?.let {
        MenuRow("pause_achievements", PixelIcons.TROPHY, stringResource(R.string.achievements), stringResource(R.string.pause_menu_achievements_summary)) { actions.onOptionSelected(it) }
    }
    state.isPerformanceOverlayEnabled?.let { enabled ->
        PerformanceOverlayRow(enabled) {
            state.isPerformanceOverlayEnabled = it
            actions.onPerformanceOverlayChanged(it)
        }
    }
}

@Composable
private fun PerformanceOverlayRow(enabled: Boolean, onChanged: (Boolean) -> Unit) {
    val label = stringResource(if (enabled) R.string.pause_menu_on else R.string.pause_menu_off)
    val toggle = Modifier.semantics {
        role = Role.Switch
        toggleableState = ToggleableState(enabled)
        stateDescription = label
    }
    MenuRow(
        tag = "pause_perf_overlay",
        icon = PixelIcons.PERF_CHART,
        title = stringResource(R.string.performance_overlay),
        summary = stringResource(R.string.pause_menu_performance_overlay_summary),
        modifier = toggle,
        trailing = {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(5))) {
                PixelText(label, style = PixelTheme.typography.small, maxLines = 1)
                PixelSwitch(enabled)
            }
        },
    ) {
        onChanged(!enabled)
    }
}

@Composable
internal fun SystemTab(state: PixelPauseMenuState, actions: PauseMenuActions) {
    val content = state.content
    content.options[PauseEntry.SETTINGS]?.let {
        MenuRow("pause_settings", PixelIcons.GEAR, stringResource(R.string.settings), stringResource(R.string.pause_menu_settings_summary)) { actions.onOptionSelected(it) }
    }
    if (!content.isFirmware) {
        MenuRow("pause_game_settings", PixelIcons.GAME_SETTINGS, stringResource(R.string.pause_menu_game_settings), stringResource(R.string.pause_menu_game_settings_summary), enabled = false) {}
    }
    content.options[PauseEntry.RESET]?.let {
        MenuRow("pause_reset", PixelIcons.REFRESH, stringResource(R.string.reset), stringResource(R.string.pause_menu_reset_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.EXIT]?.let {
        MenuRow("pause_exit", PixelIcons.EXIT, stringResource(R.string.exit), stringResource(R.string.pause_menu_exit_summary), danger = true) { actions.onOptionSelected(it) }
    }
}

// A full-width row with an icon, a title and a one-line summary, and an arrow unless something else goes on the right
@Composable
private fun MenuRow(
    tag: String,
    icon: PixelIcon,
    title: String,
    summary: String,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    danger: Boolean = false,
    trailing: @Composable () -> Unit = { PixelIconImage(PixelIcons.ARROW_RIGHT) },
    onClick: () -> Unit,
) {
    val item = rememberMenuItem(tag, onClick, enabled)
    val dangerColor = if (danger) PixelTheme.palette.danger else null
    PixelButton(
        onClick = item.onClick,
        modifier = item.modifier.then(modifier).fillMaxWidth().height(cellsDp(pixelTileCells(LIST_ROW_HEIGHT, PixelTheme.typography.label, PixelTheme.typography.small))),
        focused = item.focused,
        enabled = enabled,
        contentAlignment = Alignment.CenterStart,
    ) {
        Row(Modifier.fillMaxWidth().padding(horizontal = cellsDp(6)), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(6))) {
            val ink = LocalPixelInk.current
            PixelIconImage(icon, ink = dangerColor?.let { PixelInk(it, ink.shadow) } ?: ink)
            Column(Modifier.weight(1f)) {
                PixelText(title, style = PixelTheme.typography.label, maxLines = 1)
                PixelText(summary, style = PixelTheme.typography.small, maxLines = 1)
            }
            trailing()
        }
    }
}
