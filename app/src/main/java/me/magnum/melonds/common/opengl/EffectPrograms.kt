package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.BloomShaders
import me.magnum.melonds.common.opengl.shaders.DepthOfFieldShaders
import me.magnum.melonds.common.opengl.shaders.ShadeShaders
import me.magnum.melonds.common.opengl.shaders.SunShaders
import me.magnum.melonds.common.opengl.shaders.TiltShiftShaders
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LogTags
import kotlin.reflect.KProperty0

// Bloom bright passes for light textures, and the shade and sun apply passes that leave the lights that are on lit.
private const val LIGHTS_DEFINE = "LIGHTS"
// Bloom bright passes for 3D-only pixels.
private const val ONLY_3D_DEFINE = "ONLY_3D"
// The bloom's last pass without the glow, and that one or the depth of field's with the haze
private const val NO_GLOW_DEFINE = "NO_GLOW"
private const val HAZE_DEFINE = "HAZE"

/** Programs a Lua effect only uses together, in the order its passes take them; [failure] says what a failed build leaves out. */
enum class ProgramSet(private val failure: String, val defines: List<String>, private vararg val shaders: KProperty0<ShaderProgramSource>) {
    TILT_SHIFT_BLUR(
        "the blur is left out", emptyList(), TiltShiftShaders::TiltShiftHorizontalPrePassShader, TiltShiftShaders::TiltShiftVerticalPrePassShader,
    ),
    TILT_SHIFT_COLOR("the color boost is left out", emptyList(), TiltShiftShaders::TiltShiftColorPrePassShader),
    BLOOM(
        "the glow is left out", emptyList(), BloomShaders::BloomBrightPrePassShader, BloomShaders::BloomBlurHorizontalPrePassShader,
        BloomShaders::BloomBlurVerticalPrePassShader,
    ),
    BRIGHT_ONLY_3D("the 2D glows too", listOf(ONLY_3D_DEFINE), BloomShaders::BloomBrightPrePassShader),
    BRIGHT_LIGHTS("the lights glow like the rest", listOf(LIGHTS_DEFINE), BloomShaders::BloomBrightPrePassShader),
    BRIGHT_ONLY_3D_LIGHTS("the lights glow like the rest", listOf(ONLY_3D_DEFINE, LIGHTS_DEFINE), BloomShaders::BloomBrightPrePassShader),
    COMBINE("the vignette is left out", listOf(NO_GLOW_DEFINE), BloomShaders::BloomCombinePrePassShader),
    COMBINE_GLOW("the glow is left out", emptyList(), BloomShaders::BloomCombinePrePassShader),
    COMBINE_HAZE("the haze is left out", listOf(NO_GLOW_DEFINE, HAZE_DEFINE), BloomShaders::BloomCombinePrePassShader),
    COMBINE_GLOW_HAZE("the glow is left out", listOf(HAZE_DEFINE), BloomShaders::BloomCombinePrePassShader),
    DEPTH_OF_FIELD(
        "the blur is left out", emptyList(), DepthOfFieldShaders::DepthOfFieldFocusShader, DepthOfFieldShaders::DepthOfFieldRadiusPrePassShader,
        DepthOfFieldShaders::DepthOfFieldHorizontalPrePassShader, DepthOfFieldShaders::DepthOfFieldVerticalPrePassShader,
    ),
    DEPTH_OF_FIELD_HAZE(
        "the haze keeps its own pass", listOf(HAZE_DEFINE), DepthOfFieldShaders::DepthOfFieldRadiusPrePassShader,
        DepthOfFieldShaders::DepthOfFieldVerticalPrePassShader,
    ),
    SHADE(
        "the shading is left out", emptyList(), ShadeShaders::ShadeDownsamplePrePassShader, ShadeShaders::ShadeBlurHorizontalPrePassShader,
        ShadeShaders::ShadeBlurVerticalPrePassShader, ShadeShaders::ShadeApplyPrePassShader,
    ),
    SHADE_LIGHTS("the lights are shaded too", listOf(LIGHTS_DEFINE), ShadeShaders::ShadeApplyPrePassShader),
    SUN(
        "the shadows are left out", emptyList(), SunShaders::SunMarchPrePassShader, SunShaders::SunBlurHorizontalPrePassShader,
        SunShaders::SunBlurVerticalPrePassShader, SunShaders::SunApplyPrePassShader,
    ),
    SUN_LIGHTS("the lights are shadowed too", listOf(LIGHTS_DEFINE), SunShaders::SunApplyPrePassShader);

    /** Builds the programs for all contexts of the current one's share group; null, and none left, if one fails. */
    fun build(): List<Shader>? {
        val built = ArrayList<Shader>(shaders.size)
        for (shader in shaders) {
            val name = (listOf(shader.name) + defines).joinToString("+")
            val start = System.nanoTime()
            val program = ShaderFactory.createShaderProgramOrNull(shader.get(), extraDefines = defines, name = name)
            if (program == null) {
                Log.e("EffectPrograms", "$name failed to build, so $failure")
                built.forEach(Shader::delete)
                return null
            }
            built += program
            DebugLog.info(LogTags.DEBUG, "EFFECTBUILD: $name, ${(System.nanoTime() - start) / 100_000 / 10f} ms on ${Thread.currentThread().name}")
        }
        // Another context only sees a program whole once it was finished here and is bound there afterwards, as every pass does (GL ES 3.2, D.3)
        GLES30.glFinish()
        return built
    }
}

enum class BuildState {
    PENDING,
    READY,
    FAILED,
}

/** What the effects' choice of passes (EffectChoice.kt) goes by. */
interface ProgramStates {
    /** Starts the build on the first call. */
    fun ask(set: ProgramSet): BuildState

    /** Whether [set] can be used, without asking for it. */
    fun isReady(set: ProgramSet): Boolean
}

/** The Lua effects' programs, for all surfaces of one present context and whatever filter they have, built on the thread [startBuild] hands them to; GL thread only. */
class EffectPrograms(private val startBuild: (BackgroundBuild<*>) -> Unit) : ProgramStates {

    // A set's build while it runs, then its programs; no state before the first ask
    private class Slot {
        var state: BuildState? = null
        var build: BackgroundBuild<List<Shader>>? = null
        var programs: List<Shader>? = null
    }

    private val slots = Array(ProgramSet.entries.size) { Slot() }

    /** Counts the sets that finished, so a frame drawn before one did is known. */
    var finishedBuilds = 0
        private set

    /** Whether a set was still being built when it was asked for, since this was last set to false. */
    var isPending = false

    override fun ask(set: ProgramSet): BuildState {
        val slot = slots[set.ordinal]
        if (slot.state == null) {
            val build = BackgroundBuild(set::build) { it.forEach(Shader::delete) }
            slot.state = BuildState.PENDING
            slot.build = build
            startBuild(build)
        }
        update(slot)
        val state = slot.state ?: BuildState.PENDING
        if (state == BuildState.PENDING) {
            isPending = true
        }
        return state
    }

    override fun isReady(set: ProgramSet): Boolean {
        val slot = slots[set.ordinal]
        update(slot)
        return slot.state == BuildState.READY
    }

    /** The programs of [set] in its order, asked for if they weren't; null while they're built and if that failed. */
    fun get(set: ProgramSet): List<Shader>? = if (ask(set) == BuildState.READY) slots[set.ordinal].programs else null

    private fun update(slot: Slot) {
        val build = slot.build ?: return
        if (build.isFinished()) {
            slot.programs = build.take()
            slot.build = null
            slot.state = if (slot.programs != null) BuildState.READY else BuildState.FAILED
            finishedBuilds++
        }
    }

    /** Deletes the programs once no pipeline uses them anymore; a build that still runs deletes its own when it's done. */
    fun delete() {
        slots.forEach { slot ->
            slot.programs?.forEach(Shader::delete)
            slot.programs = null
            slot.build?.drop()
            slot.build = null
        }
    }
}

/** A pipeline's passes with the programs of [set], made when those are ready; GL thread only. */
internal class EffectPasses<T : Any>(
    private val programs: EffectPrograms,
    private val set: ProgramSet,
    private val make: (List<Shader>) -> T,
    private val deleteTargets: (T) -> Unit = {},
) {
    /** The passes if they were made. */
    var value: T? = null
        private set

    /** The passes, whose programs are asked for on the first call; null while they're built and if that failed. */
    fun get(): T? {
        if (value == null) {
            value = programs.get(set)?.let(make)
        }
        return value
    }

    /** Leaves the programs, which other pipelines use. */
    fun delete() {
        value?.let(deleteTargets)
        value = null
    }
}
