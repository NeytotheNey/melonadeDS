package me.magnum.melonds.impl.dtos.rom

import com.google.gson.Gson
import com.google.gson.JsonObject
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RomDtoTest {

    private val gson = Gson()

    private fun dto(system: RomSystem?) = RomDto(
        name = "Game",
        developerName = "",
        fileName = "Game.gba",
        uri = "content://game",
        parentTreeUri = null,
        config = RomConfigDto.fromModel(RomConfig()),
        isDsiWareTitle = false,
        retroAchievementsHash = "",
        system = system,
    )

    @Test
    fun entrySavedBeforeGbaSupportLoadsAsDs() {
        val json = gson.toJsonTree(dto(RomSystem.GBA)).asJsonObject.apply { remove("system") }

        assertEquals(RomSystem.DS, gson.fromJson(json, RomDto::class.java).romSystem())
    }

    @Test
    fun gbaEntryIsSavedAndLoaded() {
        val json = gson.toJson(dto(RomSystem.GBA))

        assertEquals(RomSystem.GBA, gson.fromJson(json, RomDto::class.java).romSystem())
    }

    @Test
    fun systemIsSavedUnderItsName() {
        val json: JsonObject = gson.toJsonTree(dto(RomSystem.GBA)).asJsonObject

        assertEquals("GBA", json.get("system").asString)
    }

    @Test
    fun entrySavedBeforeTheFileSizeAndTimeLoadsAsUnknown() {
        val json = gson.toJsonTree(dto(RomSystem.DS).copy(fileSize = 1, fileLastModified = 2)).asJsonObject.apply {
            remove("fileSize")
            remove("fileLastModified")
        }

        val loaded = gson.fromJson(json, RomDto::class.java)

        assertNull(loaded.fileSize)
        assertNull(loaded.fileLastModified)
    }

    @Test
    fun fileSizeAndTimeAreSavedAndLoaded() {
        val json = gson.toJson(dto(RomSystem.DS).copy(fileSize = 123, fileLastModified = 456))

        val loaded = gson.fromJson(json, RomDto::class.java)

        assertEquals(123L, loaded.fileSize)
        assertEquals(456L, loaded.fileLastModified)
    }

    @Test
    fun aFieldTheParserDoesNotKnowIsSkipped() {
        // How a build without the file size and time reads a file this build saved
        val json = gson.toJsonTree(dto(RomSystem.DS)).asJsonObject.apply { addProperty("fieldOfALaterBuild", 7) }

        assertEquals("Game", gson.fromJson(json, RomDto::class.java).name)
    }
}
