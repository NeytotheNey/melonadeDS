package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.TiltShift
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** What a script's effects are drawn with while their programs are built: what shows stays on, and nothing shows that the script didn't ask for. */
class EffectChoiceTest {

    private class FakePrograms : ProgramStates {
        val states = mutableMapOf<ProgramSet, BuildState>()

        override fun ask(set: ProgramSet): BuildState = states.getOrPut(set) { BuildState.PENDING }

        override fun isReady(set: ProgramSet): Boolean = states[set] == BuildState.READY

        fun finish(vararg sets: ProgramSet) = sets.forEach { states[it] = BuildState.READY }

        fun fail(vararg sets: ProgramSet) = sets.forEach { states[it] = BuildState.FAILED }

        /** Finishes all that was asked for. */
        fun finishAsked() = states.keys.toList().forEach { finish(it) }
    }

    private val programs = FakePrograms()
    private val choice = BloomChoice(programs)

    private val glow = Bloom(strength = 1f, threshold = 0.6f, radius = 4f, vignette = 0f, vignetteSize = 0.5f)
    private val glowOfAll = glow.copy(onlyThreeD = false)
    private val nothing = glow.copy(strength = 0f)

    private fun pick(bloom: Bloom?, hasDepth: Boolean = true, isDepthPending: Boolean = false) = choice.pick(bloom, hasDepth, isDepthPending)

    /** Draws [bloom] until everything it asks for is built. */
    private fun show(bloom: Bloom, hasDepth: Boolean = true) {
        repeat(3) {
            pick(bloom, hasDepth)
            programs.finishAsked()
        }
        pick(bloom, hasDepth)
    }

    private fun assertNothingDrawn() {
        assertEquals(NO_COMBINE, choice.combine)
        assertFalse(choice.hasGlow)
        assertFalse(choice.hasHaze)
        assertEquals(0, choice.bright)
    }

    @Test
    fun theVariantsHaveTheirBitsDefines() {
        BRIGHT_SETS.forEachIndexed { variant, set ->
            assertEquals(variant and BRIGHT_ONLY_3D != 0, "ONLY_3D" in set.defines)
            assertEquals(variant and BRIGHT_LIGHTS != 0, "LIGHTS" in set.defines)
        }
        COMBINE_SETS.forEachIndexed { variant, set ->
            assertEquals(variant and COMBINE_GLOW == 0, "NO_GLOW" in set.defines)
            assertEquals(variant and COMBINE_HAZE != 0, "HAZE" in set.defines)
        }
    }

    @Test
    fun noBloomAsksForNothing() {
        pick(null)
        assertNothingDrawn()
        assertTrue(programs.states.isEmpty())
    }

    @Test
    fun aGlowWaitsForAllItsPrograms() {
        pick(glow)
        assertEquals(setOf(ProgramSet.BLOOM, ProgramSet.BRIGHT_ONLY_3D, ProgramSet.COMBINE_GLOW), programs.states.keys)
        for (set in listOf(ProgramSet.COMBINE_GLOW, ProgramSet.BLOOM)) {
            programs.finish(set)
            pick(glow)
            assertNothingDrawn()
        }
        programs.finish(ProgramSet.BRIGHT_ONLY_3D)
        pick(glow)
        assertTrue(choice.hasGlow)
        assertEquals(BRIGHT_ONLY_3D, choice.bright)
        assertEquals(COMBINE_GLOW, choice.combine)
    }

    @Test
    fun aGlowStaysOnWhileTheHazesVariantIsBuilt() {
        show(glow)
        val withHaze = glow.copy(haze = 0.5f)
        pick(withHaze)
        assertTrue(choice.hasGlow)
        assertFalse(choice.hasHaze)
        assertEquals(COMBINE_GLOW, choice.combine)
        programs.finishAsked()
        pick(withHaze)
        assertTrue(choice.hasGlow)
        assertTrue(choice.hasHaze)
        assertEquals(COMBINE_GLOW or COMBINE_HAZE, choice.combine)
    }

    @Test
    fun aHazeStaysOnWhileTheGlowIsBuilt() {
        show(nothing.copy(haze = 0.5f))
        // Built for a glow before, which mustn't take the haze's place
        programs.finish(ProgramSet.COMBINE_GLOW)
        val withGlow = glow.copy(haze = 0.5f)
        pick(withGlow)
        assertTrue(choice.hasHaze)
        assertFalse(choice.hasGlow)
        assertEquals(COMBINE_HAZE, choice.combine)
        programs.finishAsked()
        pick(withGlow)
        assertTrue(choice.hasHaze)
        assertTrue(choice.hasGlow)
    }

    private fun pickHazeInBlur(bloom: Bloom): Boolean {
        pick(bloom)
        return pickHazeInBlur(bloom, choice, programs)
    }

    @Test
    fun theHazeStaysOnWhileItsVariantOfTheBlurIsBuilt() {
        val haze = nothing.copy(haze = 0.5f)
        // Nothing to take over before the combine pass has the haze
        assertFalse(pickHazeInBlur(haze))
        assertFalse(ProgramSet.DEPTH_OF_FIELD_HAZE in programs.states)
        programs.finishAsked()
        assertFalse(pickHazeInBlur(haze))
        assertEquals(COMBINE_HAZE, choice.combine)
        programs.finishAsked()
        assertTrue(pickHazeInBlur(haze))
        // For when the depth of field stops
        assertEquals(COMBINE_HAZE, choice.combine)
    }

    @Test
    fun theBlurKeepsTheHazeUntilAGlowShows() {
        show(nothing.copy(haze = 0.5f))
        programs.finish(ProgramSet.DEPTH_OF_FIELD_HAZE)
        val withGlow = glow.copy(haze = 0.5f)
        assertTrue(pickHazeInBlur(withGlow))
        programs.finish(ProgramSet.COMBINE_GLOW_HAZE)
        assertTrue(pickHazeInBlur(withGlow))
        programs.finishAsked()
        assertFalse(pickHazeInBlur(withGlow))
        assertTrue(choice.hasGlow && choice.hasHaze)
    }

    @Test
    fun theBlurLeavesTheHazeToAVignettesPass() {
        show(nothing.copy(haze = 0.5f))
        programs.finish(ProgramSet.DEPTH_OF_FIELD_HAZE)
        assertFalse(pickHazeInBlur(nothing.copy(haze = 0.5f, vignette = 0.4f)))
        assertEquals(COMBINE_HAZE, choice.combine)
        assertFalse(pickHazeInBlur(nothing))
    }

    @Test
    fun aHazeVariantOfTheBlurThatFailsLeavesItToTheCombinePass() {
        show(nothing.copy(haze = 0.5f))
        programs.fail(ProgramSet.DEPTH_OF_FIELD_HAZE)
        assertFalse(pickHazeInBlur(nothing.copy(haze = 0.5f)))
        assertTrue(choice.hasHaze)
    }

    @Test
    fun aVariantWithMoreDrawsLessUntilTheRightOneIsBuilt() {
        show(glow.copy(haze = 0.5f))
        pick(glow)
        assertTrue(choice.hasGlow)
        assertFalse(choice.hasHaze)
        assertEquals(COMBINE_GLOW or COMBINE_HAZE, choice.combine)
        programs.finishAsked()
        pick(glow)
        assertEquals(COMBINE_GLOW, choice.combine)
    }

    @Test
    fun theVignetteStaysOnThroughEveryChange() {
        val vignette = nothing.copy(vignette = 0.4f)
        show(vignette)
        for (next in listOf(glow.copy(vignette = 0.4f), nothing.copy(vignette = 0.4f, haze = 0.5f), vignette)) {
            pick(next)
            assertTrue(choice.combine != NO_COMBINE)
            programs.finishAsked()
        }
    }

    @Test
    fun aVariantThatShowedTheGlowAddsNoneOnceItIsOff() {
        show(glow)
        pick(nothing.copy(vignette = 0.4f))
        assertEquals(COMBINE_GLOW, choice.combine)
        assertFalse(choice.hasGlow)
        pick(nothing.copy(haze = 0.5f))
        assertNothingDrawn()
    }

    @Test
    fun anOnly3dGlowDoesNotLightThe2dWhileItsVariantIsBuilt() {
        pick(glow)
        programs.finish(ProgramSet.BLOOM, ProgramSet.COMBINE_GLOW)
        pick(glow)
        assertNothingDrawn()
        // Nor in the frames before the depth
        pick(glow, hasDepth = false)
        assertNothingDrawn()
    }

    @Test
    fun aGlowOfAllStaysOnWhenItBecomesOnly3d() {
        show(glowOfAll)
        assertEquals(0, choice.bright)
        pick(glow)
        assertTrue(choice.hasGlow)
        assertEquals(0, choice.bright)
        pick(glow)
        assertTrue(choice.hasGlow)
        programs.finishAsked()
        pick(glow)
        assertEquals(BRIGHT_ONLY_3D, choice.bright)
    }

    @Test
    fun aGlowKeepsItsVariantWhileTheLightsOneIsBuilt() {
        show(glow)
        val withLights = glow.copy(lights = true)
        pick(withLights)
        assertTrue(choice.hasGlow)
        assertEquals(BRIGHT_ONLY_3D, choice.bright)
        programs.finishAsked()
        pick(withLights)
        assertEquals(BRIGHT_ONLY_3D or BRIGHT_LIGHTS, choice.bright)
    }

    @Test
    fun anOnly3dGlowStartsWithTheOtherOnly3dVariant() {
        show(glow.copy(lights = true))
        pick(null)
        pick(glow)
        assertTrue(choice.hasGlow)
        assertEquals(BRIGHT_ONLY_3D or BRIGHT_LIGHTS, choice.bright)
    }

    @Test
    fun withoutDepthTheGlowIsOfAll() {
        show(glow, hasDepth = false)
        assertTrue(choice.hasGlow)
        assertEquals(0, choice.bright)
        // As when the lights are added there
        pick(glow.copy(lights = true), hasDepth = false)
        assertTrue(choice.hasGlow)
    }

    @Test
    fun aPendingDepthHoldsTheGlow() {
        show(glow.copy(vignette = 0.4f))
        pick(glow.copy(vignette = 0.4f), hasDepth = false, isDepthPending = true)
        assertFalse(choice.hasGlow)
        assertTrue(choice.combine != NO_COMBINE)
        pick(glowOfAll, hasDepth = false, isDepthPending = true)
        assertTrue(choice.hasGlow)
    }

    @Test
    fun failedVariantsDropWhatTheyAdd() {
        val all = glow.copy(haze = 0.5f, lights = true)
        programs.fail(ProgramSet.COMBINE_GLOW_HAZE, ProgramSet.BRIGHT_ONLY_3D_LIGHTS)
        programs.finish(ProgramSet.BLOOM, ProgramSet.COMBINE_HAZE, ProgramSet.COMBINE_GLOW, ProgramSet.BRIGHT_ONLY_3D)
        pick(all)
        assertEquals(COMBINE_HAZE, choice.combine)
        assertFalse(choice.hasGlow)
        pick(all.copy(haze = 0f))
        assertEquals(COMBINE_GLOW, choice.combine)
        assertEquals(BRIGHT_ONLY_3D, choice.bright)
        programs.fail(ProgramSet.BRIGHT_ONLY_3D)
        pick(all.copy(haze = 0f))
        assertTrue(choice.hasGlow)
        assertEquals(0, choice.bright)
        programs.fail(ProgramSet.BLOOM)
        pick(all.copy(haze = 0f))
        assertNothingDrawn()
    }

    private val shade = LitChoice(programs, ProgramSet.SHADE, ProgramSet.SHADE_LIGHTS)
    private val glowWithLights = glow.copy(lights = true)

    private fun assertShade(isShown: Boolean, leavesLights: Boolean) {
        assertEquals(isShown, shade.isShown)
        assertEquals(leavesLights, shade.leavesLights)
    }

    private fun pickWithShade(bloom: Bloom?, isDepthPending: Boolean = false) {
        pick(bloom, isDepthPending = isDepthPending)
        shade.pick(isWanted = true, hasLights = choice.hasLights)
    }

    @Test
    fun aShadeThatStartsWithLightsWaitsForBothSets() {
        pickWithShade(glowWithLights)
        assertTrue(programs.states.keys.containsAll(listOf(ProgramSet.SHADE, ProgramSet.SHADE_LIGHTS)))
        programs.finish(ProgramSet.SHADE)
        pickWithShade(glowWithLights)
        assertShade(isShown = false, leavesLights = false)
        // The glow's own programs are still built
        programs.finish(ProgramSet.SHADE_LIGHTS)
        pickWithShade(glowWithLights)
        assertFalse(choice.hasGlow)
        assertShade(isShown = true, leavesLights = true)
        programs.finishAsked()
        pickWithShade(glowWithLights)
        assertTrue(choice.hasGlow)
        assertShade(isShown = true, leavesLights = true)
    }

    @Test
    fun aShadeThatShowsStaysOnWhileItsLightsSetIsBuilt() {
        programs.finish(ProgramSet.SHADE)
        pickWithShade(glow)
        assertShade(isShown = true, leavesLights = false)
        assertFalse(ProgramSet.SHADE_LIGHTS in programs.states)
        repeat(2) {
            pickWithShade(glowWithLights)
            assertShade(isShown = true, leavesLights = false)
        }
        programs.finish(ProgramSet.SHADE_LIGHTS)
        pickWithShade(glowWithLights)
        assertShade(isShown = true, leavesLights = true)
        pickWithShade(null)
        assertShade(isShown = true, leavesLights = false)
    }

    @Test
    fun aShadeThatStoppedWaitsAgain() {
        programs.finish(ProgramSet.SHADE)
        pickWithShade(null)
        shade.pick(isWanted = false, hasLights = false)
        assertShade(isShown = false, leavesLights = false)
        pickWithShade(glowWithLights)
        assertShade(isShown = false, leavesLights = false)
    }

    @Test
    fun failedSetsLeaveThePlainShadeOrNone() {
        programs.finish(ProgramSet.SHADE)
        programs.fail(ProgramSet.SHADE_LIGHTS)
        pickWithShade(glowWithLights)
        assertShade(isShown = true, leavesLights = false)
        programs.fail(ProgramSet.SHADE)
        pickWithShade(glowWithLights)
        assertShade(isShown = false, leavesLights = false)
    }

    @Test
    fun aGlowThatNeverComesLeavesNoLightsLit() {
        programs.finish(ProgramSet.SHADE, ProgramSet.SHADE_LIGHTS)
        pickWithShade(glowWithLights, isDepthPending = true)
        assertShade(isShown = true, leavesLights = false)
        programs.fail(ProgramSet.COMBINE_GLOW)
        pickWithShade(glowWithLights)
        assertShade(isShown = true, leavesLights = false)
        programs.states.remove(ProgramSet.COMBINE_GLOW)
        programs.fail(ProgramSet.BLOOM)
        pickWithShade(glowWithLights)
        assertShade(isShown = true, leavesLights = false)
        pick(glowWithLights, hasDepth = false)
        assertFalse(choice.hasLights)
    }

    private val blur = TiltShift(top = 1f, bottom = 1f, center = 0.5f, width = 0.2f, radius = 2f, saturation = 1.2f)
    private val colorOnly = blur.copy(radius = 0f)

    @Test
    fun tiltShiftWaitsForItsPrograms() {
        assertEquals(TiltShiftChoice.NONE, pickTiltShiftPasses(null, programs))
        assertTrue(programs.states.isEmpty())
        assertEquals(TiltShiftChoice.NONE, pickTiltShiftPasses(blur, programs))
        assertEquals(setOf(ProgramSet.TILT_SHIFT_BLUR), programs.states.keys)
        programs.finishAsked()
        assertEquals(TiltShiftChoice.BLUR, pickTiltShiftPasses(blur, programs))
    }

    @Test
    fun theColorBoostStaysOnWhileTheOtherPassesAreBuilt() {
        programs.finish(ProgramSet.TILT_SHIFT_COLOR)
        assertEquals(TiltShiftChoice.COLOR, pickTiltShiftPasses(blur, programs))
        assertEquals(TiltShiftChoice.NONE, pickTiltShiftPasses(blur.copy(saturation = 1f), programs))
        programs.states.clear()
        programs.finish(ProgramSet.TILT_SHIFT_BLUR)
        assertEquals(TiltShiftChoice.BLUR, pickTiltShiftPasses(colorOnly, programs))
        programs.finishAsked()
        assertEquals(TiltShiftChoice.COLOR, pickTiltShiftPasses(colorOnly, programs))
    }

    @Test
    fun aFailedBlurLeavesTheColorBoost() {
        programs.fail(ProgramSet.TILT_SHIFT_BLUR)
        programs.finish(ProgramSet.TILT_SHIFT_COLOR)
        assertEquals(TiltShiftChoice.COLOR, pickTiltShiftPasses(blur, programs))
        programs.fail(ProgramSet.TILT_SHIFT_COLOR)
        assertEquals(TiltShiftChoice.NONE, pickTiltShiftPasses(blur, programs))
    }
}
