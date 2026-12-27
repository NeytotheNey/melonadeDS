package me.magnum.melonds.impl.dtos.rom

import com.google.gson.Gson
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class RomModsConfigDtoTest {

    @Test
    fun oldConfigsLoadWithNoOptions() {
        val json = """{"wideViewWidth":null,"luaScriptFolder":null,"luaScripts":[{"fileName":"aim.lua","enabled":true}]}"""

        val config = Gson().fromJson(json, RomModsConfigDto::class.java).toModel()

        assertEquals(listOf(RomLuaScript("aim.lua", enabled = true)), config.luaScripts)
    }

    @Test
    fun optionsSurviveSavingAndLoading() {
        val gson = Gson()
        val json = """{"luaScripts":[{"fileName":"aim.lua","enabled":false,"options":{"speed":"7","bad":null}}]}"""

        val config = gson.fromJson(json, RomModsConfigDto::class.java).toModel()
        assertEquals(listOf(RomLuaScript("aim.lua", enabled = false, options = mapOf("speed" to "7"))), config.luaScripts)

        val reloaded = gson.fromJson(gson.toJson(RomModsConfigDto.fromModel(config)), RomModsConfigDto::class.java).toModel()
        assertEquals(config, reloaded)
    }

    // Configs saved before the global widescreen default have no "switched off" choice, so a null width follows the default
    @Test
    fun wideOffIsFalseForOldConfigsAndKeepsItsValue() {
        val gson = Gson()
        val old = gson.fromJson("""{"wideViewWidth":null}""", RomModsConfigDto::class.java).toModel()
        assertEquals(false, old.wideOff)

        val off = old.copy(wideOff = true)
        assertEquals(off, gson.fromJson(gson.toJson(RomModsConfigDto.fromModel(off)), RomModsConfigDto::class.java).toModel())
    }

    @Test
    fun expandIsOffForOldConfigsAndStoredOnlyWhenOn() {
        val gson = Gson()
        val old = gson.fromJson("""{"wideCamera":true}""", RomModsConfigDto::class.java).toModel()
        assertEquals(false, old.gbaExpand)
        assertEquals(false, gson.toJson(RomModsConfigDto.fromModel(old)).contains("gbaExpand"))

        val on = old.copy(gbaExpand = true)
        val json = gson.toJson(RomModsConfigDto.fromModel(on))
        assertTrue(json.contains("\"gbaExpand\":true"))
        assertEquals(on, gson.fromJson(json, RomModsConfigDto::class.java).toModel())
    }

    @Test
    fun autoZoomOnTextIsOnForOldConfigsAndKeepsItsValue() {
        val gson = Gson()
        val old = gson.fromJson("""{"wideCamera":true}""", RomModsConfigDto::class.java).toModel()
        assertEquals(true, old.wideCameraZoomOnText)

        val off = old.copy(wideCameraZoomOnText = false)
        val json = gson.toJson(RomModsConfigDto.fromModel(off))
        assertTrue(json.contains("\"wideCameraZoomOnText\":false"))
        assertEquals(off, gson.fromJson(json, RomModsConfigDto::class.java).toModel())
    }
}
