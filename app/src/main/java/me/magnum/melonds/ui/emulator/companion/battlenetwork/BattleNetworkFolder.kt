package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.graphics.Bitmap

/** A battle chip as the game's ROM has it; [damage] is empty for a chip without any. */
internal class BattleNetworkChip(val name: String, val description: String, val damage: String, val icon: Bitmap, val picture: Bitmap) {
    companion object {
        const val ICON_SIZE = 16
        const val PICTURE_WIDTH = 64
        const val PICTURE_HEIGHT = 56
    }
}

/** [code] is the chip's letter or *, or empty if the game's memory has neither there. */
internal data class BattleNetworkSlot(val chip: BattleNetworkChip, val code: String)

/** The chips in folder order, null for an empty slot; [usedSlots] has a bit for each one sent or given up for ADD in the current battle. */
internal data class BattleNetworkFolder(val slots: List<BattleNetworkSlot?>, private val usedSlots: Int) {
    val chipsLeft: Int
        get() = slots.indices.count { slots[it] != null && !isUsed(it) }

    fun isUsed(slot: Int) = usedSlots ushr slot and 1 != 0

    companion object {
        const val COLUMNS = 6
        const val ROWS = 5
        const val SIZE = COLUMNS * ROWS
    }
}

/** Makes the folder of what the emulator read, and keeps the chips that are in it. */
internal class BattleNetworkFolderReader(private val loadChip: (id: Int) -> BattleNetworkChip?) {
    private var chips = emptyMap<Int, BattleNetworkChip>()
    private var lastValues = IntArray(0)
    private var slots = emptyList<BattleNetworkSlot?>()

    /** [values] has each slot's chip ID, or 0 for none, and from bit 16 on its code, 0 for A to 25 for Z and 26 for *. */
    fun read(values: IntArray, usedSlots: Int): BattleNetworkFolder {
        if (!values.contentEquals(lastValues)) {
            val ids = values.map { it and ID_MASK }.filter { it != 0 }.distinct()
            chips = ids.mapNotNull { id -> (chips[id] ?: loadChip(id))?.let { id to it } }.toMap()
            slots = values.map { value -> chips[value and ID_MASK]?.let { BattleNetworkSlot(it, getLetter(value ushr CODE_SHIFT)) } }
            // Without all of them, as when the game has just ended, it tries again
            lastValues = if (chips.size == ids.size) values else IntArray(0)
        }
        return BattleNetworkFolder(slots, usedSlots)
    }

    private fun getLetter(code: Int) = CODES.getOrNull(code)?.toString().orEmpty()

    private companion object {
        const val ID_MASK = 0xFFFF
        const val CODE_SHIFT = 16
        const val CODES = "ABCDEFGHIJKLMNOPQRSTUVWXYZ*"
    }
}
