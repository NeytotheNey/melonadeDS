package me.magnum.melonds.common.opengl

import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.TiltShift

// The bright pass's variants that read the frame's depth, as bits; 0 is the pass that doesn't
internal const val BRIGHT_ONLY_3D = 1
internal const val BRIGHT_LIGHTS = 2
// The combine pass's variants, as bits; -1 is no combine pass
internal const val COMBINE_GLOW = 1
internal const val COMBINE_HAZE = 2
internal const val NO_COMBINE = -1
private const val NO_BRIGHT = -1

/** The programs of each bright and combine variant, by its bits; the bright pass without depth is one of [ProgramSet.BLOOM]. */
internal val BRIGHT_SETS = listOf(ProgramSet.BLOOM, ProgramSet.BRIGHT_ONLY_3D, ProgramSet.BRIGHT_LIGHTS, ProgramSet.BRIGHT_ONLY_3D_LIGHTS)
internal val COMBINE_SETS = listOf(ProgramSet.COMBINE, ProgramSet.COMBINE_GLOW, ProgramSet.COMBINE_HAZE, ProgramSet.COMBINE_GLOW_HAZE)

internal enum class TiltShiftChoice {
    NONE,
    BLUR,
    COLOR,
}

/** The passes that draw [tiltShift]; while one kind is built, the other keeps the color boost on, as both boost alike. */
internal fun pickTiltShiftPasses(tiltShift: TiltShift?, programs: ProgramStates): TiltShiftChoice {
    if (tiltShift == null) {
        return TiltShiftChoice.NONE
    }
    if (tiltShift.hasBlur) {
        val blur = programs.ask(ProgramSet.TILT_SHIFT_BLUR)
        if (blur == BuildState.READY) {
            return TiltShiftChoice.BLUR
        }
        if (blur == BuildState.PENDING) {
            return if (tiltShift.hasColorBoost && programs.isReady(ProgramSet.TILT_SHIFT_COLOR)) TiltShiftChoice.COLOR else TiltShiftChoice.NONE
        }
    }
    // With no blur only the color boost is left, in one pass, so the boost doesn't jump.
    if (!tiltShift.hasColorBoost) {
        return TiltShiftChoice.NONE
    }
    return when (programs.ask(ProgramSet.TILT_SHIFT_COLOR)) {
        BuildState.READY -> TiltShiftChoice.COLOR
        BuildState.PENDING -> if (programs.isReady(ProgramSet.TILT_SHIFT_BLUR)) TiltShiftChoice.BLUR else TiltShiftChoice.NONE
        BuildState.FAILED -> TiltShiftChoice.NONE
    }
}

/** The passes of the shading ([SHADE][ProgramSet.SHADE]) or the sun shadows, whose [lightsSet] leaves the bloom's lights lit; GL thread only. */
internal class LitChoice(private val programs: ProgramStates, private val set: ProgramSet, private val lightsSet: ProgramSet) {
    /** Whether the frame has the effect. */
    var isShown = false
        private set

    /** Whether [lightsSet] draws it. */
    var leavesLights = false
        private set

    /** Picks for the frame about to be drawn; an effect that starts waits for [lightsSet], or its lights would be dark first and then jump to lit. */
    fun pick(isWanted: Boolean, hasLights: Boolean) {
        val state = if (isWanted) programs.ask(set) else BuildState.FAILED
        val lightsState = if (state != BuildState.FAILED && hasLights) programs.ask(lightsSet) else BuildState.FAILED
        isShown = state == BuildState.READY && (isShown || lightsState != BuildState.PENDING)
        leavesLights = isShown && lightsState == BuildState.READY
    }
}

/** The variants that draw a script's glow, haze and vignette: while one is built, what already shows stays on through an older one; GL thread only. */
internal class BloomChoice(private val programs: ProgramStates) {
    /** The bright pass's variant, for a frame with [hasGlow]. */
    var bright = 0
        private set

    /** The combine pass's variant, or [NO_COMBINE]; it can have the glow or the haze when the frame has none, which then add nothing. */
    var combine = NO_COMBINE
        private set
    var hasGlow = false
        private set
    var hasHaze = false
        private set

    /** Whether the glow has lights, which the shading and the sun shadows leave lit; also while its programs are still built, so the lights don't jump when it starts. */
    var hasLights = false
        private set

    // The last bright variant that drew the glow the script asked for, so none while an only-3D glow had no depth yet
    private var shownBright = NO_BRIGHT

    /** Picks for the frame about to be drawn, after the last pick's was. */
    fun pick(bloom: Bloom?, hasDepth: Boolean, isDepthPending: Boolean) {
        if (bloom == null) {
            bright = 0
            combine = NO_COMBINE
            hasGlow = false
            hasHaze = false
            hasLights = false
            shownBright = NO_BRIGHT
            return
        }

        val hasGlowPrograms = bloom.hasBloom && programs.ask(ProgramSet.BLOOM) != BuildState.FAILED
        val newBright = if (hasGlowPrograms) pickBright(bloom, hasDepth) else NO_BRIGHT
        val wantsGlow = hasGlowPrograms && !bloom.isGlowHeld(isDepthPending)
        val wantsHaze = bloom.hasHaze && hasDepth
        val wanted = wantedCombine(wantsGlow, wantsHaze)
        val newCombine = pickCombine(wanted, bloom.hasVignette)

        val canGlow = wantsGlow && newBright != NO_BRIGHT && programs.isReady(ProgramSet.BLOOM)
        hasGlow = canGlow && newCombine != NO_COMBINE && (newCombine and COMBINE_GLOW) != 0
        hasHaze = wantsHaze && newCombine != NO_COMBINE && (newCombine and COMBINE_HAZE) != 0
        combine = if (hasGlow || hasHaze || bloom.hasVignette) newCombine else NO_COMBINE
        bright = if (hasGlow) newBright else 0
        hasLights = bloom.hasLights && hasDepth && (wanted and COMBINE_GLOW) != 0
        if (!hasGlow) {
            shownBright = NO_BRIGHT
        } else if (hasDepth || !bloom.onlyThreeD) {
            shownBright = newBright
        }
    }

    /** The bright variant to use now, or [NO_BRIGHT] to wait for one, as an only-3D glow mustn't light up the 2D meanwhile. */
    private fun pickBright(bloom: Bloom, hasDepth: Boolean): Int {
        var wanted = (if (bloom.onlyThreeD) BRIGHT_ONLY_3D else 0) or (if (bloom.hasLights) BRIGHT_LIGHTS else 0)
        if (wanted == (BRIGHT_ONLY_3D or BRIGHT_LIGHTS) && programs.ask(BRIGHT_SETS[wanted]) == BuildState.FAILED) {
            wanted = BRIGHT_ONLY_3D
        }
        val state = if (wanted == 0) BuildState.READY else programs.ask(BRIGHT_SETS[wanted])
        if (state == BuildState.FAILED) {
            return 0
        }
        if (!hasDepth) {
            // A frame before the depth waits too, or the glow would go out again when the depth comes
            return if (state == BuildState.READY || hasGlow || !bloom.onlyThreeD) 0 else NO_BRIGHT
        }
        return when {
            state == BuildState.READY -> wanted
            shownBright != NO_BRIGHT -> shownBright
            !bloom.onlyThreeD -> 0
            programs.isReady(BRIGHT_SETS[wanted xor BRIGHT_LIGHTS]) -> wanted xor BRIGHT_LIGHTS
            else -> NO_BRIGHT
        }
    }

    /** The combine variant for what's wanted, dropping the glow then the haze if a variant doesn't build. */
    private fun wantedCombine(wantsGlow: Boolean, wantsHaze: Boolean): Int {
        var wanted = (if (wantsGlow) COMBINE_GLOW else 0) or (if (wantsHaze) COMBINE_HAZE else 0)
        if ((wanted and COMBINE_GLOW) != 0 && programs.ask(COMBINE_SETS[wanted]) == BuildState.FAILED) {
            wanted = wanted and COMBINE_GLOW.inv()
        }
        if ((wanted and COMBINE_HAZE) != 0 && programs.ask(COMBINE_SETS[wanted]) == BuildState.FAILED) {
            wanted = wanted and COMBINE_HAZE.inv()
        }
        return wanted
    }

    /** The combine variant to use now. */
    private fun pickCombine(wanted: Int, hasVignette: Boolean): Int {
        if (wanted == 0 && !hasVignette) {
            return NO_COMBINE
        }
        return when (programs.ask(COMBINE_SETS[wanted])) {
            BuildState.READY -> wanted
            BuildState.FAILED -> NO_COMBINE
            BuildState.PENDING -> pickBuiltCombine(wanted)
        }
    }

    /** One that has all of [wanted] draws the same picture, else the one that shows keeps what it has. */
    private fun pickBuiltCombine(wanted: Int): Int {
        for (variant in wanted + 1 until COMBINE_SETS.size) {
            if ((variant and wanted) == wanted && programs.isReady(COMBINE_SETS[variant])) {
                return variant
            }
        }
        return combine
    }
}

/** Whether the depth of field's vertical pass draws the haze that [choice] picked; a glow and a vignette go over the haze, so with one the combine pass draws it. */
internal fun pickHazeInBlur(bloom: Bloom?, choice: BloomChoice, programs: ProgramStates): Boolean {
    val isHazeAlone = bloom != null && choice.hasHaze && !choice.hasGlow && !bloom.hasVignette
    return isHazeAlone && programs.ask(ProgramSet.DEPTH_OF_FIELD_HAZE) == BuildState.READY
}
