package me.magnum.melonds.ui.emulator.pause

import android.view.KeyEvent
import androidx.annotation.StringRes
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.ImageBitmap
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.ui.emulator.model.PauseMenu
import kotlin.math.abs
import kotlin.math.max

enum class PauseMenuTab(@StringRes val label: Int, val tag: String) {
    GAME(R.string.pause_menu_tab_game, "pause_tab_game"),
    STATES(R.string.pause_menu_tab_states, "pause_tab_states"),
    TOOLS(R.string.pause_menu_tab_tools, "pause_tab_tools"),
    SYSTEM(R.string.pause_menu_tab_system, "pause_tab_system"),
}

enum class SaveStateMode {
    SAVE,
    LOAD,
}

/** A save over a used slot, or a load, that waits for the player to confirm it; [askedFrom] is the tag of the item that asked. */
class SlotQuestion(val slot: SaveStateSlot, val mode: SaveStateMode, val askedFrom: String)

/** The steps of the Multiplayer page on the Tools tab; a session shows in place of any of them. */
enum class MultiplayerStep {
    START,
    JOIN,
    ADDRESS,
}

/** The pause menu's look, frozen frame, open tab, save or load mode and controller focus; the host forwards its keys to [handleKey]. */
@Stable
class PauseMenuState internal constructor(content: PauseMenuContent, style: TerminalStyle, dark: Boolean, screenCount: Int) {
    constructor(menu: PauseMenu, style: TerminalStyle, dark: Boolean, screenCount: Int = 1) : this(PauseMenuContent(menu), style, dark, screenCount)

    /** What the menu offers, which a screen opened from it can change. */
    internal var content by mutableStateOf(content)
        private set

    /** Whether something the menu opened is over it; its keys and touches do nothing until that closes. */
    var isCovered by mutableStateOf(false)
        private set

    /** Goes up each time the slots have to be listed again. */
    internal var slotListing by mutableIntStateOf(0)
        private set

    var style by mutableStateOf(style)
    var dark by mutableStateOf(dark)

    /** The game's screens as they stood at the pause, null for one whose picture hasn't come in or couldn't be taken. */
    internal var frozenScreens by mutableStateOf(List<ImageBitmap?>(screenCount.coerceAtLeast(1)) { null })

    /** The game's save slots: empty stand-ins that take the real ones' place until they're listed, then updated when one is deleted. */
    var slots by mutableStateOf(if (content.hasSlots) emptySlots() else emptyList())
        private set

    /** Whether the slot listing is done (even when it came back empty and the stand-ins stayed); until then the slot actions do nothing. */
    var slotsLoaded by mutableStateOf(false)
        private set

    val canSave: Boolean get() = content.allowsSave && slotsLoaded
    val canLoad: Boolean get() = content.allowsLoad && slotsLoaded
    val tabs: List<PauseMenuTab> get() = content.tabs

    /** The performance overlay switch, null where the menu doesn't offer it. */
    var isPerformanceOverlayEnabled by mutableStateOf(content.isPerformanceOverlayEnabled)
        internal set

    var tab by mutableStateOf(PauseMenuTab.GAME)
        private set
    var mode by mutableStateOf(if (content.allowsSave) SaveStateMode.SAVE else SaveStateMode.LOAD)
        internal set

    val quickSlots: List<SaveStateSlot> get() = if (content.hasSlots) pickQuickSlots(slots) else emptyList()

    /** The slot waiting for the player to confirm its deletion, if any. */
    var pendingDelete by mutableStateOf<SaveStateSlot?>(null)
        private set

    /** The save or load waiting for the player to confirm it, if any. */
    var slotQuestion by mutableStateOf<SlotQuestion?>(null)
        private set

    /** Whether the reset waits for the player to confirm it. */
    var isResetPending by mutableStateOf(false)
        private set

    /** The open step of the Multiplayer page, null while the Tools tab shows its rows. */
    var multiplayerStep by mutableStateOf<MultiplayerStep?>(null)
        private set

    /** Whether a question waits for an answer in place of the open tab. */
    internal val isConfirming: Boolean get() = pendingDelete != null || slotQuestion != null || isResetPending

    /** The slot being deleted off the main thread; the host runs the delete and reports back to [onSlotDeleted]. */
    var deleting by mutableStateOf<SaveStateSlot?>(null)
        private set

    internal val focus = PauseMenuFocus(TAG_RESUME)

    // Only the release of a press the menu saw acts, so the press that opened the menu can't also close it
    private val pressedKeys = mutableSetOf<Int>()

    /** Something opens over the menu; false if something already did. */
    fun cover(): Boolean {
        if (isCovered) return false
        isCovered = true
        // Their releases go to what is over the menu
        pressedKeys.clear()
        return true
    }

    fun uncover() {
        isCovered = false
        pressedKeys.clear()
    }

    /** Takes over what [menu] offers now, on the same tab and with the same focus where they are still there. */
    fun refresh(menu: PauseMenu) {
        val newContent = PauseMenuContent(menu)
        content = newContent
        isPerformanceOverlayEnabled = newContent.isPerformanceOverlayEnabled
        if (mode == SaveStateMode.LOAD && !newContent.allowsLoad) mode = SaveStateMode.SAVE
        if (mode == SaveStateMode.SAVE && !newContent.allowsSave) mode = SaveStateMode.LOAD
        if (tab !in newContent.tabs) openTab(PauseMenuTab.GAME)
        if (PauseEntry.MULTIPLAYER !in newContent.options) closeMultiplayer()
        if (newContent.hasSlots && slots.isEmpty()) slots = emptySlots()
        slotListing++
    }

    /** Moves the focus to an item that is there, for once the items of a [refresh] are composed. */
    internal fun ensureFocus() {
        if (!isConfirming) focus.ensureFocus(tab)
    }

    /** Opens [tab] with the focus on [focusTag], or on the tab's first item. */
    fun openTab(tab: PauseMenuTab, focusTag: String? = null) {
        if (tab == this.tab && focusTag == null) closeMultiplayer()
        // Reopening the open tab without a focus tag changes nothing else, so its focus and any open confirm stay
        if (tab !in tabs || (tab == this.tab && focusTag == null)) return
        pendingDelete = null
        slotQuestion = null
        isResetPending = false
        multiplayerStep = null
        this.tab = tab
        focus.focused = focusTag ?: if (tab == PauseMenuTab.GAME) TAG_RESUME else null
        // A tab still composed from a quick round trip won't register again to claim a null focus
        focus.ensureFocus(tab)
    }

    // The screen whose items keys may act on: the open tab, or none while a confirm (driven from here) is up
    private val currentScreen: PauseMenuTab? get() = if (isConfirming) null else tab

    /** Opens [step] of the Multiplayer page with the focus on its first item. */
    fun openMultiplayer(step: MultiplayerStep) {
        if (tab != PauseMenuTab.TOOLS || step == multiplayerStep) return
        multiplayerStep = step
        focus.focused = null
    }

    private fun closeMultiplayer() {
        if (multiplayerStep == null) return
        multiplayerStep = null
        focus.focused = TAG_MULTIPLAYER
    }

    /** Cancels an open confirm, goes a step back or goes back to the Game tab; returns false when already on Game with nothing to cancel, so the caller closes the menu. */
    fun back(): Boolean {
        if (pendingDelete != null) {
            cancelDelete()
            return true
        }
        if (slotQuestion != null) {
            cancelSlot()
            return true
        }
        if (isResetPending) {
            cancelReset()
            return true
        }
        when (multiplayerStep) {
            null -> Unit
            MultiplayerStep.START -> {
                closeMultiplayer()
                return true
            }
            MultiplayerStep.JOIN -> {
                openMultiplayer(MultiplayerStep.START)
                return true
            }
            MultiplayerStep.ADDRESS -> {
                openMultiplayer(MultiplayerStep.JOIN)
                return true
            }
        }
        if (tab == PauseMenuTab.GAME) return false
        openTab(PauseMenuTab.GAME)
        return true
    }

    /** Handles the menu's controller keys: D-pad moves, A selects, B goes back, Y deletes a slot, L and R switch tabs, START resumes. */
    fun handleKey(event: KeyEvent, actions: PauseMenuActions): Boolean {
        if (isCovered) return event.keyCode in NAVIGATION_KEYS
        return when (event.action) {
            KeyEvent.ACTION_DOWN -> onKeyDown(event)
            KeyEvent.ACTION_UP -> onKeyUp(event.keyCode, actions)
            else -> false
        }
    }

    private fun onKeyDown(event: KeyEvent): Boolean {
        val isFirstPress = event.repeatCount == 0
        if (isFirstPress && event.keyCode in RELEASE_KEYS) {
            pressedKeys.add(event.keyCode)
        }
        if (isConfirming && moveInConfirm(event.keyCode, isFirstPress)) return true
        when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_UP -> focus.move(currentScreen, 0, -1)
            KeyEvent.KEYCODE_DPAD_DOWN -> focus.move(currentScreen, 0, 1)
            KeyEvent.KEYCODE_DPAD_LEFT -> focus.move(currentScreen, -1, 0)
            KeyEvent.KEYCODE_DPAD_RIGHT -> focus.move(currentScreen, 1, 0)
            KeyEvent.KEYCODE_BUTTON_L1 -> if (isFirstPress) switchTab(-1)
            KeyEvent.KEYCODE_BUTTON_R1 -> if (isFirstPress) switchTab(1)
            !in RELEASE_KEYS -> return false
        }
        return true
    }

    private fun onKeyUp(keyCode: Int, actions: PauseMenuActions): Boolean {
        val wasPressed = pressedKeys.remove(keyCode)
        when (keyCode) {
            in SELECT_KEYS -> if (wasPressed) select(actions)
            KeyEvent.KEYCODE_BUTTON_B -> if (wasPressed && !back()) actions.onResume()
            KeyEvent.KEYCODE_BUTTON_START -> if (wasPressed) actions.onResume()
            KeyEvent.KEYCODE_BUTTON_Y -> if (wasPressed) focusedSlot()?.let { requestDelete(it) }
            !in NAVIGATION_KEYS -> return false
        }
        return true
    }

    /** Opens the States tab in [mode] with the focus on [focusTag]. */
    fun openStates(mode: SaveStateMode, focusTag: String?) {
        val allowed = if (mode == SaveStateMode.SAVE) canSave else canLoad
        if (!allowed) return
        this.mode = mode
        openTab(PauseMenuTab.STATES, focusTag)
    }

    // Driven from here, not from the registered items that lag a composition behind, and repeats are swallowed so a held D-pad can't pick the button that loses something
    private fun moveInConfirm(keyCode: Int, isFirstPress: Boolean): Boolean {
        val target = when (keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_UP -> TAG_CONFIRM
            KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_DOWN -> TAG_CONFIRM_CANCEL
            else -> return false
        }
        if (isFirstPress) {
            focus.focused = target
        }
        return true
    }

    private fun select(actions: PauseMenuActions) {
        val slot = pendingDelete
        val isConfirmed = focus.focused == TAG_CONFIRM
        when {
            slot != null -> if (isConfirmed) confirmDelete(slot) else cancelDelete()
            slotQuestion != null -> if (isConfirmed) confirmSlot(actions) else cancelSlot()
            isResetPending -> if (isConfirmed) confirmReset(actions) else cancelReset()
            else -> focus.select(currentScreen)
        }
    }

    /** Asks to confirm the reset, with the focus on Cancel. */
    fun requestReset() {
        if (tab != PauseMenuTab.SYSTEM || isResetPending) return
        isResetPending = true
        focus.focused = TAG_CONFIRM_CANCEL
    }

    /** Resets the game, which closes the menu, if that still waits for confirmation. */
    fun confirmReset(actions: PauseMenuActions) {
        if (!isResetPending) return
        cancelReset()
        content.options[PauseEntry.RESET]?.let { actions.onOptionSelected(it) }
    }

    fun cancelReset() {
        if (!isResetPending) return
        isResetPending = false
        focus.focused = TAG_RESET
    }

    /** Whether [slot] can't be used yet: the slots aren't listed or it's being deleted, so taps and keys on it are ignored. */
    fun isSlotBusy(slot: SaveStateSlot) = !slotsLoaded || deleting?.slot == slot.slot

    /** Shows the listed slots; an empty listing (an unreadable folder) keeps the empty stand-ins. */
    internal fun onSlotsLoaded(listed: List<SaveStateSlot>) {
        slots = listed.ifEmpty { emptySlots() }
        slotsLoaded = true
    }

    /** Saves to or loads [slot], which closes the menu; a used slot asks first, with the focus on Save or Load as in the PC version. */
    fun useSlot(slot: SaveStateSlot, mode: SaveStateMode, askedFrom: String, actions: PauseMenuActions) {
        if (isConfirming || isSlotBusy(slot)) return
        if (slot.exists) {
            slotQuestion = SlotQuestion(slot, mode, askedFrom)
            focus.focused = TAG_CONFIRM
        } else if (mode == SaveStateMode.SAVE) {
            actions.onSaveToSlot(slot)
        }
    }

    /** Does what [slotQuestion] asks, if it's still up. */
    fun confirmSlot(actions: PauseMenuActions) {
        val question = slotQuestion ?: return
        cancelSlot()
        when (question.mode) {
            SaveStateMode.SAVE -> actions.onSaveToSlot(question.slot)
            SaveStateMode.LOAD -> actions.onLoadFromSlot(question.slot)
        }
    }

    fun cancelSlot() {
        val question = slotQuestion ?: return
        slotQuestion = null
        focus.focused = question.askedFrom
    }

    /** Asks to confirm deleting [slot], a saved slot on the States tab, with the focus on Cancel. */
    fun requestDelete(slot: SaveStateSlot) {
        if (tab != PauseMenuTab.STATES || !slot.exists || isConfirming || deleting != null) return
        pendingDelete = slot
        focus.focused = TAG_CONFIRM_CANCEL
    }

    /** Starts deleting [slot] if it's still the one waiting for confirmation. */
    fun confirmDelete(slot: SaveStateSlot) {
        if (pendingDelete != slot || deleting != null) return
        pendingDelete = null
        deleting = slot
        focus.focused = slotTag(slot.slot)
    }

    fun cancelDelete() {
        val slot = pendingDelete ?: return
        pendingDelete = null
        focus.focused = slotTag(slot.slot)
    }

    /** Shows the slots after [slot] was deleted, or as they were when [newSlots] is null because the delete failed. */
    internal fun onSlotDeleted(slot: SaveStateSlot, newSlots: List<SaveStateSlot>?) {
        if (deleting != slot) return
        deleting = null
        if (newSlots == null) return
        // A listing that came back empty still leaves the other slots as they were and this one empty
        slots = newSlots.ifEmpty { slots.map { if (it.slot == slot.slot) SaveStateSlot(it.slot, false, null, null) else it } }
    }

    /** Whether Y would delete something: a saved slot has the focus on the States tab and no delete is pending or running. */
    val canDeleteFocusedSlot: Boolean get() = pendingDelete == null && deleting == null && slotsLoaded && focusedSlot()?.exists == true

    private fun focusedSlot(): SaveStateSlot? {
        if (tab != PauseMenuTab.STATES) return null
        return slots.firstOrNull { slotTag(it.slot) == focus.focused }
    }

    /** Opens the tab [step] tabs away, wrapping around. */
    fun switchTab(step: Int) {
        val index = tabs.indexOf(tab)
        if (index < 0) {
            openTab(PauseMenuTab.GAME)
            return
        }
        openTab(tabs[Math.floorMod(index + step, tabs.size)])
    }

    companion object {
        const val TAG_RESUME = "pause_resume"
        const val TAG_RESET = "pause_reset"
        const val TAG_MULTIPLAYER = "pause_multiplayer"
        const val TAG_CONFIRM = "pause_confirm"
        const val TAG_CONFIRM_CANCEL = "pause_confirm_cancel"

        private val SELECT_KEYS = setOf(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER)
        private val RELEASE_KEYS = SELECT_KEYS + setOf(KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_Y)
        private val NAVIGATION_KEYS = RELEASE_KEYS + setOf(
            KeyEvent.KEYCODE_DPAD_UP,
            KeyEvent.KEYCODE_DPAD_DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT,
            KeyEvent.KEYCODE_DPAD_RIGHT,
            KeyEvent.KEYCODE_BUTTON_L1,
            KeyEvent.KEYCODE_BUTTON_R1,
        )
    }
}

private const val SLOT_COUNT = 9

private fun emptySlots() = List(SLOT_COUNT) { SaveStateSlot(it, false, null, null) }

/** The items the controller can focus, by tag and the screen (tab) they were composed for; keys only act on the current screen's items, as the rest are on their way out. */
internal class PauseMenuFocus(initialFocus: String?) {
    var focused by mutableStateOf(initialFocus)

    private class Item(val screen: PauseMenuTab, val select: () -> Unit) {
        var bounds = Rect.Zero
    }

    private val items = LinkedHashMap<String, Item>()

    /** Adds an item, focused if nothing is, and returns the handle [unregister] takes so an older item can't remove a newer one's tag. */
    fun register(tag: String, screen: PauseMenuTab, select: () -> Unit): Any {
        val item = Item(screen, select)
        items[tag] = item
        if (focused == null) {
            focused = tag
        }
        return item
    }

    fun unregister(tag: String, handle: Any) {
        if (items[tag] === handle) {
            items.remove(tag)
        }
    }

    fun setBounds(tag: String, bounds: Rect) {
        items[tag]?.bounds = bounds
    }

    private fun focusedItem(screen: PauseMenuTab?): Item? = focused?.let { items[it] }?.takeIf { it.screen == screen }

    /** Puts the focus on the screen's first registered item when the focused one isn't there, leaving it as it is when the screen has none yet. */
    fun ensureFocus(screen: PauseMenuTab?) {
        if (focusedItem(screen) == null) {
            items.entries.firstOrNull { it.value.screen == screen }?.let { focused = it.key }
        }
    }

    /** Selects the focused item if it's on [screen]; otherwise only moves the focus to one that is, so a key never acts on a guessed item. */
    fun select(screen: PauseMenuTab?) {
        val item = focusedItem(screen)
        if (item == null) {
            ensureFocus(screen)
            return
        }
        item.select()
    }

    fun move(screen: PauseMenuTab?, dx: Int, dy: Int) {
        val current = focusedItem(screen)
        if (current == null) {
            ensureFocus(screen)
            return
        }
        nearest(current, dx, dy)?.let { focused = it }
    }

    // Items in line with the focused one win, then the closest; others score by Android's major and minor axis weighting
    private fun nearest(from: Item, dx: Int, dy: Int): String? {
        var best: String? = null
        var bestScore = Float.MAX_VALUE
        val source = from.bounds
        for ((tag, item) in items) {
            if (item === from || item.screen != from.screen) continue
            val target = item.bounds
            val gap = when {
                dx > 0 -> target.left - source.right
                dx < 0 -> source.left - target.right
                dy > 0 -> target.top - source.bottom
                else -> source.top - target.bottom
            }
            if (gap < -OVERLAP_SLACK) continue
            val inLine = if (dx != 0) target.top < source.bottom && target.bottom > source.top else target.left < source.right && target.right > source.left
            val offset = if (dx != 0) abs(target.center.y - source.center.y) else abs(target.center.x - source.center.x)
            val distance = max(gap, 0f)
            val score = if (inLine) distance + offset / 4 else OUT_OF_LINE + 13 * distance * distance + offset * offset
            if (score < bestScore) {
                bestScore = score
                best = tag
            }
        }
        return best
    }

    private companion object {
        const val OVERLAP_SLACK = 1f
        const val OUT_OF_LINE = 1e9f
    }
}
