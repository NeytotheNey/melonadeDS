package me.magnum.melonds.common.opengl

import android.util.Log
import me.magnum.melonds.common.opengl.shaders.TiltShiftShaders

private const val TAG = "VideoFilterPipeline"

/** A script's tilt-shift blur and color boost, one of [VideoFilterPipeline]'s effects, drawn by [PassChain.renderPass]; GL thread only. */
internal class TiltShiftEffect(private val gpuMemory: KotlinGpuMemory) {
    // Built the first time a script asks for the blur, so that everyone else pays nothing for it; stays null if it can't be built
    private val tiltShiftPasses = BuiltOnce(::buildTiltShiftPasses, TiltShiftPasses::delete)
    // The same for a script that only asks for the color boost right now, which needs none of the above
    private val tiltShiftColorPass = BuiltOnce(::buildTiltShiftColorPass, PrePass::delete)

    /** The blur's passes, built on the first ask; null if they can't be built. */
    fun getPasses(): TiltShiftPasses? = tiltShiftPasses.get()

    /** The color boost's one pass, built on the first ask; null if it can't be built. */
    fun getColorPass(): PrePass? = tiltShiftColorPass.get()

    fun delete() {
        tiltShiftPasses.delete()
        tiltShiftColorPass.delete()
    }

    private fun buildTiltShiftPasses(): TiltShiftPasses? {
        val horizontal = ShaderFactory.createShaderProgramOrNull(TiltShiftShaders.TiltShiftHorizontalPrePassShader)
        val vertical = ShaderFactory.createShaderProgramOrNull(TiltShiftShaders.TiltShiftVerticalPrePassShader)
        if (horizontal != null && vertical != null) {
            return TiltShiftPasses(PrePass(horizontal, 1, false, gpuMemory), PrePass(vertical, 1, false, gpuMemory))
        }
        // The frame is drawn without the blur rather than not at all
        Log.e(TAG, "Tilt-shift shaders failed to build, so the blur is left out")
        horizontal?.delete()
        vertical?.delete()
        return null
    }

    private fun buildTiltShiftColorPass(): PrePass? {
        val shader = ShaderFactory.createShaderProgramOrNull(TiltShiftShaders.TiltShiftColorPrePassShader)
        if (shader == null) {
            // The frame is drawn without the color boost rather than not at all
            Log.e(TAG, "Tilt-shift color shader failed to build, so the color boost is left out")
            return null
        }
        return PrePass(shader, 1, false, gpuMemory)
    }

    class TiltShiftPasses(val horizontal: PrePass, val vertical: PrePass) {
        fun delete() {
            horizontal.delete()
            vertical.delete()
        }
    }
}
