package me.magnum.melonds.ui.emulator.companion.battlenetwork

import android.graphics.Bitmap
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class BattleNetworkFolderTest {

    private val loadedIds = mutableListOf<Int>()
    private val reader = BattleNetworkFolderReader { id ->
        loadedIds += id
        createChip("Chip$id")
    }

    @Test
    fun theFolderHasEachChipWithItsLetter() {
        val folder = reader.read(values(0 to chip(1, 0), 1 to chip(2, 25)), usedSlots = 0)
        assertEquals("Chip1", folder.slots[0]?.chip?.name)
        assertEquals("A", folder.slots[0]?.code)
        assertEquals("Z", folder.slots[1]?.code)
        assertNull(folder.slots[2])
        assertEquals(BattleNetworkFolder.SIZE, folder.slots.size)
    }

    @Test
    fun aCodeThatIsNoLetterIsLeftOut() {
        val folder = reader.read(values(0 to chip(1, 26), 1 to chip(1, 27), 2 to chip(1, 255), 3 to chip(1, 0xFFFF)), usedSlots = 0)
        assertEquals(listOf("*", "", "", ""), folder.slots.take(4).map { it?.code })
    }

    @Test
    fun anIdCanHaveMoreThanEightBits() {
        val folder = reader.read(values(0 to chip(270, 2), 1 to chip(14, 2)), usedSlots = 0)
        assertEquals(listOf("Chip270", "Chip14"), folder.slots.take(2).map { it?.chip?.name })
        assertEquals("C", folder.slots[0]?.code)
    }

    @Test
    fun usedChipsAreNotLeft() {
        val folder = reader.read(IntArray(BattleNetworkFolder.SIZE) { chip(3, 1) }, usedSlots = 1 or (1 shl 13) or (1 shl 29))
        assertEquals(27, folder.chipsLeft)
        assertTrue(folder.isUsed(0) && folder.isUsed(13) && folder.isUsed(29))
        assertFalse(folder.isUsed(1))
    }

    @Test
    fun anEmptySlotDoesNotCount() {
        assertEquals(1, reader.read(values(0 to chip(1, 0), 1 to chip(1, 0)), usedSlots = 0b101).chipsLeft)
    }

    @Test
    fun eachChipIsLoadedOnceWhileItIsInTheFolder() {
        val first = reader.read(values(0 to chip(1, 0), 1 to chip(1, 1), 2 to chip(2, 0)), usedSlots = 0)
        assertEquals(first, reader.read(values(0 to chip(1, 0), 1 to chip(1, 1), 2 to chip(2, 0)), usedSlots = 0))
        val second = reader.read(values(0 to chip(1, 0)), usedSlots = 0)
        assertSame(first.slots[0]?.chip, second.slots[0]?.chip)
        assertEquals(listOf(1, 2), loadedIds)
        reader.read(values(0 to chip(2, 0)), usedSlots = 0)
        assertEquals(listOf(1, 2, 2), loadedIds)
    }

    @Test
    fun aChipThatCouldNotBeLoadedIsTriedAgain() {
        var isGameRunning = false
        val reader = BattleNetworkFolderReader { if (isGameRunning) createChip("Chip$it") else null }
        assertNull(reader.read(values(0 to chip(1, 0)), usedSlots = 0).slots[0])
        isGameRunning = true
        assertEquals("Chip1", reader.read(values(0 to chip(1, 0)), usedSlots = 0).slots[0]?.chip?.name)
    }

    private fun chip(id: Int, code: Int) = id or (code shl 16)

    private fun values(vararg slots: Pair<Int, Int>) = IntArray(BattleNetworkFolder.SIZE).apply { slots.forEach { (slot, value) -> this[slot] = value } }

    private fun createChip(name: String) = BattleNetworkChip(name, "", "", createBitmap(), createBitmap())

    // The stub that unit tests run with has no factory that works
    private fun createBitmap(): Bitmap = Bitmap::class.java.getDeclaredConstructor().apply { isAccessible = true }.newInstance()
}
