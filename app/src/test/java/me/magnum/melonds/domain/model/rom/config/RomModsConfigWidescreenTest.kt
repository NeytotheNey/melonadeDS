package me.magnum.melonds.domain.model.rom.config

import me.magnum.melonds.domain.model.layout.WidescreenAspect
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RomModsConfigWidescreenTest {

    // A game with no choice of its own (every config saved before the global default) follows it
    @Test
    fun noChoiceFollowsTheGlobalDefault() {
        val mods = RomModsConfig()

        assertNull(mods.getEffectiveWideViewWidth(null))
        assertEquals(WidescreenAspect.RATIO_21_9.viewWidth, mods.getEffectiveWideViewWidth(WidescreenAspect.RATIO_21_9))
    }

    @Test
    fun ownWidthWinsOverTheGlobalDefault() {
        val mods = RomModsConfig(wideViewWidth = WidescreenAspect.RATIO_16_10.viewWidth)

        assertEquals(WidescreenAspect.RATIO_16_10.viewWidth, mods.getEffectiveWideViewWidth(null))
        assertEquals(WidescreenAspect.RATIO_16_10.viewWidth, mods.getEffectiveWideViewWidth(WidescreenAspect.RATIO_21_9))
    }

    @Test
    fun switchedOffStaysOffWhenTheGlobalDefaultIsOn() {
        assertNull(RomModsConfig(wideOff = true).getEffectiveWideViewWidth(WidescreenAspect.RATIO_16_9))
    }

    // A stored width the core doesn't take is still the game's own choice, so it's off as before rather than the global default
    @Test
    fun invalidOwnWidthIsOff() {
        assertNull(RomModsConfig(wideViewWidth = 301).getEffectiveWideViewWidth(WidescreenAspect.RATIO_16_9))
    }

    @Test
    fun launchFollowsTheGlobalDefault() {
        val launch = WidescreenLaunch.resolve(RomModsConfig(), null, isWideRenderer = true, defaultAspect = WidescreenAspect.RATIO_16_9)

        assertEquals(WidescreenAspect.RATIO_16_9.viewWidth, launch.automaticViewWidth)
        assertEquals(WidescreenAspect.RATIO_16_9.viewWidth, launch.viewWidth)
        assertEquals(WidescreenLaunch.OFF, WidescreenLaunch.resolve(RomModsConfig(wideOff = true), null, isWideRenderer = true, WidescreenAspect.RATIO_16_9))
        assertEquals(WidescreenLaunch.OFF, WidescreenLaunch.resolve(RomModsConfig(), null, isWideRenderer = false, WidescreenAspect.RATIO_16_9))
    }
}
