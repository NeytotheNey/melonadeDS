package me.magnum.melonds.impl.roms

import android.content.ContextWrapper
import android.net.FakeUri
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.impl.lua.LuaScriptDataStore
import me.magnum.melonds.impl.savestates.SaveStateScreenshotProvider
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/** The data keyed by a ROM's URI, after a folder change gave the ROM another one. */
class MovedRomDataTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    private val movedRomUris = MovedRomUris()
    private lateinit var luaData: LuaScriptDataStore
    private lateinit var screenshots: SaveStateScreenshotProvider

    private val oldKey = LuaScriptDataStore.getGameKey("####", "old/a.nds")!!
    private val newKey = LuaScriptDataStore.getGameKey("####", "new/a.nds")!!

    @Before
    fun setUp() {
        val context = object : ContextWrapper(null) {
            override fun getFilesDir(): File = tempFolder.root
        }
        luaData = LuaScriptDataStore(context, movedRomUris)
        screenshots = SaveStateScreenshotProvider(context, movedRomUris)
    }

    private fun moveRom(oldUri: String = "old/a.nds", newUri: String = "new/a.nds") {
        screenshots.moveRomScreenshots(oldUri, newUri)
        luaData.moveHomebrewData(oldUri, newUri)
        movedRomUris.move(oldUri, newUri)
    }

    private fun screenshot(romUri: String) = File(tempFolder.root, "ss_screenshots/${romUri.hashCode()}/1.png")

    private fun rom(uri: String) = Rom(
        name = "Game",
        developerName = "Dev",
        fileName = "a.nds",
        uri = FakeUri(uri),
        parentTreeUri = null,
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = "abc",
    )

    @Test
    fun scriptDataMovesAndARunningGameGoesOnWritingToIt() {
        luaData.write(oldKey, "s.lua", byteArrayOf(1))
        luaData.setSessionGameKey(oldKey)

        moveRom()
        assertArrayEquals(byteArrayOf(1), luaData.read(newKey, "s.lua"))

        luaData.write(oldKey, "s.lua", byteArrayOf(2))
        assertArrayEquals(byteArrayOf(2), luaData.read(newKey, "s.lua"))
    }

    @Test
    fun scriptDataOfARunningGameIsNotDeletedUnderItsNewKey() {
        luaData.write(oldKey, "s.lua", byteArrayOf(1))
        luaData.setSessionGameKey(oldKey)
        moveRom()

        // The refusal is logged, and android.util.Log is a stub that throws here
        runCatching { luaData.delete(newKey, "s.lua") }

        assertArrayEquals(byteArrayOf(1), luaData.read(newKey, "s.lua"))
    }

    @Test
    fun anEmptyTargetFolderDoesNotBlockTheMove() {
        luaData.write(newKey, "s.lua", byteArrayOf(9))
        luaData.delete(newKey, "s.lua")
        luaData.write(oldKey, "s.lua", byteArrayOf(1))
        screenshot("new/a.nds").parentFile!!.mkdirs()
        screenshot("old/a.nds").apply { parentFile!!.mkdirs() }.writeText("old")

        moveRom()

        assertArrayEquals(byteArrayOf(1), luaData.read(newKey, "s.lua"))
        assertEquals("old", screenshot("new/a.nds").readText())
    }

    @Test
    fun theMovedDataReplacesWhatAnEarlierRomLeft() {
        luaData.write(newKey, "s.lua", byteArrayOf(9))
        luaData.write(newKey, "other.lua", byteArrayOf(9))
        luaData.write(oldKey, "s.lua", byteArrayOf(1))
        screenshot("new/a.nds").apply { parentFile!!.mkdirs() }.writeText("left")
        screenshot("old/a.nds").apply { parentFile!!.mkdirs() }.writeText("old")

        moveRom()

        assertArrayEquals(byteArrayOf(1), luaData.read(newKey, "s.lua"))
        assertNull(luaData.read(newKey, "other.lua"))
        assertEquals("old", screenshot("new/a.nds").readText())
    }

    @Test
    fun anAbsentOrEmptyOldFolderLeavesTheTargetAsItIs() {
        // The script data's old folder is empty, and the screenshots have none
        luaData.write(oldKey, "s.lua", byteArrayOf(1))
        luaData.delete(oldKey, "s.lua")
        luaData.write(newKey, "s.lua", byteArrayOf(9))
        screenshot("new/a.nds").apply { parentFile!!.mkdirs() }.writeText("left")

        moveRom()

        assertArrayEquals(byteArrayOf(9), luaData.read(newKey, "s.lua"))
        assertEquals("left", screenshot("new/a.nds").readText())
    }

    @Test
    fun aRunningGameFindsItsMovedScreenshots() {
        screenshot("old/a.nds").apply { parentFile!!.mkdirs() }.writeText("old")
        moveRom()
        assertTrue(screenshot("new/a.nds").isFile)

        screenshots.deleteRomSaveStateScreenshot(rom("old/a.nds"), SaveStateSlot(1, true, null, null))

        assertFalse(screenshot("new/a.nds").exists())
    }

    @Test
    fun aSecondMoveIsFollowedAndAMoveBackEnds() {
        movedRomUris.move("a", "b")
        movedRomUris.move("b", "c")
        assertEquals("c", movedRomUris.getMovedUri("a"))
        assertEquals("c", movedRomUris.getMovedUri("b"))

        movedRomUris.move("c", "a")
        assertNull(movedRomUris.getMovedUri("a"))
        assertEquals("a", movedRomUris.getMovedUri("b"))
        assertEquals("a", movedRomUris.getMovedUri("c"))
    }

    @Test
    fun theOldAndTheNewUriAreTheSameRom() {
        movedRomUris.move("a", "b")

        assertTrue(movedRomUris.isSameRom("a", "b"))
        assertTrue(movedRomUris.isSameRom("b", "a"))
        assertTrue(movedRomUris.isSameRom("c", "c"))
        assertFalse(movedRomUris.isSameRom("a", "c"))
    }

    @Test
    fun aNewRomAtTheOldUriIsNotLedAway() {
        movedRomUris.move("a", "b")
        movedRomUris.forget("a")

        assertNull(movedRomUris.getMovedUri("a"))
    }
}
