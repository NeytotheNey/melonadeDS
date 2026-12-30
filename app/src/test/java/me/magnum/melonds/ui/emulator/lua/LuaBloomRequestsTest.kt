package me.magnum.melonds.ui.emulator.lua

import me.magnum.melonds.domain.model.render.Bloom
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LuaBloomRequestsTest {

    private val bloomA = Bloom(strength = 1f, threshold = 0.7f, radius = 3f, vignette = 0f, vignetteSize = 0.6f)
    private val bloomB = Bloom(strength = 0.5f, threshold = 0.5f, radius = 4f, vignette = 0.4f, vignetteSize = 0.5f)
    private val off = Bloom(strength = 0f, threshold = 0.7f, radius = 3f, vignette = 0f, vignetteSize = 0.6f)

    @Test
    fun theNewestRequestWinsAndStoppingFallsBack() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }

        assertEquals(bloomA, requests.onScriptRequest(0, bloomA))
        assertEquals(bloomB, requests.onScriptRequest(1, bloomB))

        assertEquals(bloomA, requests.onScriptStopped(1))
        assertNull(requests.onScriptStopped(0))
    }

    @Test
    fun stoppingAnOlderScriptKeepsTheNewestRequest() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptRequest(0, bloomA)
        requests.onScriptRequest(1, bloomB)

        assertEquals(bloomB, requests.onScriptStopped(0))
    }

    @Test
    fun aRepeatedRequestBecomesTheMostRecent() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptRequest(0, bloomA)
        requests.onScriptRequest(1, bloomB)

        assertEquals(bloomA, requests.onScriptRequest(0, bloomA))
    }

    @Test
    fun askingForNeitherDropsOnlyThatScriptsRequest() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptRequest(0, bloomA)
        requests.onScriptRequest(1, bloomB)

        assertEquals(bloomA, requests.onScriptRequest(1, off))
        assertNull(requests.onScriptRequest(0, off))
    }

    @Test
    fun aLateRequestFromAStoppedScriptIsIgnoredUntilItStartsAgain() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptStopped(0)

        assertNull(requests.onScriptRequest(0, bloomA))

        requests.onScriptStarted(0)
        assertEquals(bloomA, requests.onScriptRequest(0, bloomA))
    }

    @Test
    fun sessionEndForgetsRequestsAndStoppedScripts() {
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptRequest(0, bloomA)
        requests.onScriptStopped(1)

        assertNull(requests.onSessionEnded())
        assertNull(requests.current)
        assertEquals(bloomB, requests.onScriptRequest(1, bloomB))
    }

    @Test
    fun aGlowNeedsStrengthAndRadius() {
        assertTrue(bloomA.hasBloom)
        assertFalse(bloomA.copy(strength = 0f).hasBloom)
        assertFalse(bloomA.copy(radius = 0f).hasBloom)
        assertTrue(off.isOff)
        assertTrue(bloomA.copy(radius = 0f).isOff)
    }

    @Test
    fun aVignetteAloneKeepsItOn() {
        val vignetteOnly = off.copy(vignette = 0.5f)

        assertFalse(vignetteOnly.hasBloom)
        assertTrue(vignetteOnly.hasVignette)
        assertFalse(vignetteOnly.isOff)

        val requests = LuaEffectRequests<Bloom> { it.isOff }
        assertEquals(vignetteOnly, requests.onScriptRequest(0, vignetteOnly))
        assertNull(requests.onScriptStopped(0))
    }

    @Test
    fun aHazeAloneKeepsItOn() {
        val hazeOnly = off.copy(haze = 0.5f)

        assertFalse(hazeOnly.hasBloom)
        assertFalse(hazeOnly.hasVignette)
        assertTrue(hazeOnly.hasHaze)
        assertFalse(hazeOnly.isOff)
        assertFalse(off.hasHaze)

        val requests = LuaEffectRequests<Bloom> { it.isOff }
        assertEquals(hazeOnly, requests.onScriptRequest(0, hazeOnly))
        assertNull(requests.onScriptStopped(0))
    }

    // The glow, vignette and haze are one request, so the newest script's replaces all three, even one that only asks for the haze
    @Test
    fun theNewestRequestWinsForAllThreeTogether() {
        val hazeOnly = off.copy(haze = 0.8f, hazeColor = 0x102030)
        val requests = LuaEffectRequests<Bloom> { it.isOff }
        requests.onScriptRequest(0, bloomB.copy(haze = 0.3f))

        assertEquals(hazeOnly, requests.onScriptRequest(1, hazeOnly))
        assertEquals(bloomB.copy(haze = 0.3f), requests.onScriptStopped(1))
    }

    @Test
    fun onlyThreeDIsOnByDefault() {
        assertTrue(bloomA.onlyThreeD)
        // It doesn't turn anything on by itself
        assertTrue(off.copy(onlyThreeD = false).isOff)
    }

    @Test
    fun lightsAreOffByDefault() {
        assertFalse(bloomA.lights)
        assertFalse(bloomA.hasLights)
        assertEquals(0.65f, bloomA.lightThreshold)
        assertEquals(1f, bloomA.lightStrength)
    }

    @Test
    fun lightsOnlyCountWithAGlow() {
        assertTrue(bloomA.copy(lights = true).hasLights)
        assertFalse(bloomA.copy(lights = true, strength = 0f).hasLights)
        assertFalse(bloomA.copy(lights = true, radius = 0f).hasLights)
        // They don't turn anything on by themselves
        assertTrue(off.copy(lights = true).isOff)
        assertFalse(off.copy(lights = true, vignette = 0.5f).hasLights)
    }

    @Test
    fun onlyAThreeDGlowWaitsForTheDepth() {
        assertTrue(bloomA.isGlowHeld(isDepthPending = true))
        assertTrue(bloomA.copy(lights = true).isGlowHeld(isDepthPending = true))
        assertFalse(bloomA.copy(onlyThreeD = false, lights = true).isGlowHeld(isDepthPending = true))
        // Without a renderer that will give one it glows everywhere
        assertFalse(bloomA.isGlowHeld(isDepthPending = false))
    }

    // Both the same-frame cache and the flow to the renderers tell changes apart by equality
    @Test
    fun everyValueCountsAsAChange() {
        assertNotEquals(bloomA, bloomA.copy(strength = 1.5f))
        assertNotEquals(bloomA, bloomA.copy(threshold = 0.6f))
        assertNotEquals(bloomA, bloomA.copy(radius = 4f))
        assertNotEquals(bloomA, bloomA.copy(vignette = 0.2f))
        assertNotEquals(bloomA, bloomA.copy(vignetteSize = 0.5f))
        assertNotEquals(bloomA, bloomA.copy(onlyThreeD = false))
        assertNotEquals(bloomA, bloomA.copy(haze = 0.5f))
        assertNotEquals(bloomA, bloomA.copy(hazeColor = 0x102030))
        assertNotEquals(bloomA, bloomA.copy(hazeStart = 0.99f))
        assertNotEquals(bloomA, bloomA.copy(hazeFalloff = 0.01f))
        assertNotEquals(bloomA, bloomA.copy(lights = true))
        assertNotEquals(bloomA, bloomA.copy(lightThreshold = 0.5f))
        assertNotEquals(bloomA, bloomA.copy(lightStrength = 2f))
        assertEquals(bloomA, bloomA.copy())
    }
}
