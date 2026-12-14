package me.magnum.melonds.ui.layouteditor

import me.magnum.melonds.domain.model.GBA_ASPECT_RATIO
import me.magnum.melonds.domain.model.consoleAspectRatio
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Test

class ScreenScaleSizeTest {

    @Test
    fun aGbaScreenScalesInStepsOf240x160() {
        assertEquals(Size(480, 320), getScreenScaleSize(RomSystem.GBA, 2, GBA_ASPECT_RATIO, isWide = false))
        assertEquals(Size(720, 480), getScreenScaleSize(RomSystem.GBA, 3, null, isWide = false))
    }

    @Test
    fun aDsScreenScalesInStepsOf256x192() {
        assertEquals(Size(512, 384), getScreenScaleSize(RomSystem.DS, 2, consoleAspectRatio, isWide = false))
        assertEquals(Size(256, 192), getScreenScaleSize(RomSystem.DS, 1, null, isWide = false))
    }

    @Test
    fun aWideDsScreenKeepsTheDsHeight() {
        assertEquals(Size(683, 384), getScreenScaleSize(RomSystem.DS, 2, 16 / 9f, isWide = true))
    }
}
