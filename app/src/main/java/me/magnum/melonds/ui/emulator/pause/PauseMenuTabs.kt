package me.magnum.melonds.ui.emulator.pause

import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.semantics.toggleableState
import androidx.compose.ui.state.ToggleableState
import androidx.compose.ui.text.style.TextOverflow
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.ui.common.pixel.FLAT_ICON_SIZE
import me.magnum.melonds.ui.common.pixel.FLAT_ROW_GAP
import me.magnum.melonds.ui.common.pixel.FLAT_ROW_PADDING
import me.magnum.melonds.ui.common.pixel.FlatDetailStyle
import me.magnum.melonds.ui.common.pixel.FlatTitleStyle
import me.magnum.melonds.ui.common.pixel.LocalPixelInk
import me.magnum.melonds.ui.common.pixel.LocalPixelTileCache
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelSlotCard
import me.magnum.melonds.ui.common.pixel.PixelSwitch
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.pixelFocusOutline
import me.magnum.melonds.ui.common.pixel.pixelTileCells
import me.magnum.melonds.ui.common.pixel.rememberFlatRowBackgrounds
import me.magnum.melonds.ui.common.pixel.toInk
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons

// Sizes in cells; a tile's height takes in its focus margin, outline and lip, 8 cells in all
private const val ROW_GAP = 4
private const val GRID_BUTTON_HEIGHT = 28
private const val RESUME_WIDTH = 100
private const val RESUME_GAP = 8
private const val NARROW_RESUME_HEIGHT = 30
private const val ACTION_ROW_HEIGHT = 21
private const val MENU_ROW_HEIGHT = 28
private const val QUICK_SLOT_GAP = 2
private const val SLOT_ROW_GAP = 1
private const val SLOT_COLUMN_GAP = 3
private const val MODE_TAB_WIDTH = 48
private const val MODE_ROW_HEIGHT = 18
private const val MODE_GAP = 3

@Composable
internal fun GameTab(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    val buttons = gameButtons(state, actions)
    val resumeHeight = pixelTileCells(NARROW_RESUME_HEIGHT, PixelTheme.typography.big)
    if (wide) {
        // Resume as tall as the list beside it, which grows with large text
        val height = maxOf(buttons.size * ACTION_ROW_HEIGHT, resumeHeight)
        Row(Modifier.fillMaxWidth().heightIn(min = cellsDp(height)).height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(cellsDp(RESUME_GAP))) {
            ResumeButton(actions, Modifier.width(cellsDp(RESUME_WIDTH)).fillMaxHeight())
            GameActionList(buttons, Modifier.weight(1f))
        }
    } else {
        ResumeButton(actions, Modifier.fillMaxWidth().height(cellsDp(resumeHeight)))
        GameActionList(buttons, Modifier.fillMaxWidth())
    }
    if (state.quickSlots.isNotEmpty()) {
        QuickSlots(state, actions, screenshots, wide)
    }
}

private class GameButton(val tag: String, val icon: PixelIcon, val text: Int, val danger: Boolean = false, val onClick: () -> Unit)

private fun gameButtons(state: PixelPauseMenuState, actions: PauseMenuActions): List<GameButton> {
    val content = state.content
    return buildList {
        if (state.content.allowsSave) add(GameButton("pause_save_state", PixelIcons.QUICK_SAVE, R.string.save_state) { state.openStates(SaveStateMode.SAVE, slotTag(SaveStateSlot.QUICK_SAVE_SLOT)) })
        if (state.content.allowsLoad) add(GameButton("pause_load_state", PixelIcons.QUICK_LOAD, R.string.load_state) { state.openStates(SaveStateMode.LOAD, newestSlotTag(state.slots)) })
        content.options[PauseEntry.REWIND]?.let { add(GameButton("pause_rewind", PixelIcons.REWIND, R.string.rewind) { actions.onOptionSelected(it) }) }
        content.options[PauseEntry.SWAP_SCREENS]?.let { add(GameButton("pause_swap_screens", PixelIcons.SWAP_SCREENS, it.textResource) { actions.onOptionSelected(it) }) }
        // The same option as Exit on the System tab
        content.options[PauseEntry.EXIT]?.let {
            val text = if (content.isFirmware) R.string.exit else R.string.pause_menu_exit_game
            add(GameButton("pause_game_exit", PixelIcons.EXIT, text, danger = true) { actions.onOptionSelected(it) })
        }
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

// Flat rows with a line between them and none under the last
@Composable
private fun GameActionList(buttons: List<GameButton>, modifier: Modifier) {
    Column(modifier) {
        buttons.forEachIndexed { index, button ->
            FlatMenuRow(
                tag = button.tag,
                icon = button.icon,
                title = stringResource(button.text),
                summary = null,
                modifier = Modifier.heightIn(min = cellsDp(ACTION_ROW_HEIGHT)),
                danger = button.danger,
                divider = index < buttons.lastIndex,
                onClick = button.onClick,
            )
        }
    }
}

@Composable
private fun QuickSlots(state: PixelPauseMenuState, actions: PauseMenuActions, screenshots: Map<Int, ImageBitmap>, wide: Boolean) {
    val content = state.content
    PixelText(stringResource(R.string.pause_menu_quick_slots), style = PixelTheme.typography.caps, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
    val perRow = if (wide) state.quickSlots.size else 2
    state.quickSlots.withIndex().chunked(perRow).forEach { row ->
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(cellsDp(QUICK_SLOT_GAP))) {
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
                val quickModifier = item.modifier.weight(1f)
                PixelSlotCard(
                    name = slotName(slot),
                    date = slotDateOrStandIn(state, slot),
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
    Row(Modifier.heightIn(min = cellsDp(MODE_ROW_HEIGHT)).height(IntrinsicSize.Min), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(MODE_GAP))) {
        if (state.content.allowsSave) ModeTab(state, SaveStateMode.SAVE, stringResource(R.string.save), "pause_states_save")
        if (state.content.allowsLoad) ModeTab(state, SaveStateMode.LOAD, stringResource(R.string.pause_menu_load), "pause_states_load")
        val prompt = if (state.mode == SaveStateMode.SAVE) R.string.pause_menu_pick_save_slot else R.string.pause_menu_pick_load_slot
        BasicText(stringResource(prompt), Modifier.padding(start = cellsDp(1)), style = FlatDetailStyle.copy(color = PixelTheme.palette.muted), maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
    val loading = state.mode == SaveStateMode.LOAD
    Column(verticalArrangement = Arrangement.spacedBy(cellsDp(SLOT_ROW_GAP))) {
        state.slots.chunked(if (wide) 3 else 2).forEach { row ->
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(cellsDp(SLOT_COLUMN_GAP))) {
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
                    val slotModifier = item.modifier.weight(1f)
                    PixelSlotCard(
                        name = slotName(slot),
                        date = slotDateOrStandIn(state, slot),
                        screenshot = screenshots[slot.slot],
                        onClick = item.onClick,
                        modifier = slotModifier,
                        focused = item.focused,
                        faded = loading && state.slotsLoaded && !slot.exists,
                        onLongClick = { state.requestDelete(slot) },
                    )
                }
            }
        }
    }
}

// Until the slots are listed, a saved-looking card with a blank date line: it claims nothing, and the real card's text lands in the same place
@Composable
private fun slotDateOrStandIn(state: PixelPauseMenuState, slot: SaveStateSlot): String? {
    val date = slotDate(slot)
    return if (state.slotsLoaded) date else " "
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

// The selected or pressed mode fills with the accent band, the other is plain muted text; controller focus is the stepped outline on either
@Composable
private fun ModeTab(state: PixelPauseMenuState, mode: SaveStateMode, text: String, tag: String) {
    val item = rememberMenuItem(tag, { state.mode = mode })
    val selected = state.mode == mode
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val banded = selected || pressed
    val band = rememberFlatRowBackgrounds().band
    val palette = PixelTheme.palette
    val cache = LocalPixelTileCache.current
    val ring = remember(item.focused, palette.focus, cache) { Modifier.pixelFocusOutline(item.focused, palette.focus, cache) }
    Box(
        item.modifier
            .width(cellsDp(MODE_TAB_WIDTH))
            .fillMaxHeight()
            .then(if (banded) band else Modifier)
            .then(ring)
            .selectable(selected, interactionSource, indication = null, role = Role.Tab, onClick = item.onClick),
        contentAlignment = Alignment.Center,
    ) {
        val color = if (banded) Color(palette.accent.ink) else palette.muted
        BasicText(text, style = FlatTitleStyle.copy(color = color), maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
internal fun ToolsTab(state: PixelPauseMenuState, actions: PauseMenuActions) = Column {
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
        trailing = { color ->
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(5))) {
                BasicText(label, style = FlatDetailStyle.copy(color = color), maxLines = 1)
                PixelSwitch(enabled)
            }
        },
    ) {
        onChanged(!enabled)
    }
}

@Composable
internal fun SystemTab(state: PixelPauseMenuState, actions: PauseMenuActions) = Column {
    val content = state.content
    content.options[PauseEntry.SETTINGS]?.let {
        MenuRow("pause_settings", PixelIcons.GEAR, stringResource(R.string.settings), stringResource(R.string.pause_menu_settings_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.GAME_SETTINGS]?.let {
        MenuRow("pause_game_settings", PixelIcons.GAME_SETTINGS, stringResource(R.string.pause_menu_game_settings), stringResource(R.string.pause_menu_game_settings_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.RESET]?.let {
        MenuRow("pause_reset", PixelIcons.REFRESH, stringResource(R.string.reset), stringResource(R.string.pause_menu_reset_summary)) { actions.onOptionSelected(it) }
    }
    content.options[PauseEntry.EXIT]?.let {
        MenuRow("pause_exit", PixelIcons.EXIT, stringResource(R.string.exit), stringResource(R.string.pause_menu_exit_summary), danger = true) { actions.onOptionSelected(it) }
    }
}

// The rows of the Tools and System tabs: a flat row with a title and a summary
@Composable
private fun MenuRow(
    tag: String,
    icon: PixelIcon,
    title: String,
    summary: String,
    modifier: Modifier = Modifier,
    danger: Boolean = false,
    trailing: (@Composable (detailColor: Color) -> Unit)? = null,
    onClick: () -> Unit,
) {
    FlatMenuRow(tag, icon, title, summary, modifier.heightIn(min = cellsDp(MENU_ROW_HEIGHT)), danger, trailing = trailing, onClick = onClick)
}

/** A flat menu item as in the library list: icon, title and optional [summary]; focus or a press fills it with the accent band, else a line runs along its bottom when it has a [divider]. */
@Composable
private fun FlatMenuRow(
    tag: String,
    icon: PixelIcon,
    title: String,
    summary: String?,
    modifier: Modifier,
    danger: Boolean,
    divider: Boolean = true,
    trailing: (@Composable (detailColor: Color) -> Unit)? = null,
    onClick: () -> Unit,
) {
    val item = rememberMenuItem(tag, onClick)
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val banded = item.focused || pressed
    val palette = PixelTheme.palette
    val colors = if (banded) palette.accent else palette.tiles
    val ink = Color(colors.ink)
    val detailColor = if (banded) ink else palette.muted
    val backgrounds = rememberFlatRowBackgrounds()
    val background = when {
        banded -> backgrounds.band
        divider -> backgrounds.line
        else -> Modifier
    }
    val iconInk = if (danger && !banded) PixelInk(palette.danger, Color(colors.inkShadow)) else colors.toInk()
    Row(
        item.modifier
            .then(modifier)
            .fillMaxWidth()
            .then(background)
            .clickable(interactionSource, indication = null, role = Role.Button, onClick = item.onClick)
            .padding(horizontal = cellsDp(FLAT_ROW_PADDING)),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(cellsDp(FLAT_ROW_GAP)),
    ) {
        Box(Modifier.width(cellsDp(FLAT_ICON_SIZE)), contentAlignment = Alignment.Center) {
            PixelIconImage(icon, ink = iconInk)
        }
        Column(Modifier.weight(1f)) {
            BasicText(title, style = FlatTitleStyle.copy(color = ink), maxLines = 1, overflow = TextOverflow.Ellipsis)
            summary?.let { BasicText(it, style = FlatDetailStyle.copy(color = detailColor), maxLines = 1, overflow = TextOverflow.Ellipsis) }
        }
        trailing?.invoke(detailColor)
    }
}
