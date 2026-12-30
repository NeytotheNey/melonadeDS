package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.ShadeShaders
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Shade

private const val TAG = "VideoFilterPipeline"

/** A script's shading, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class ShadeEffect(private val gpuMemory: KotlinGpuMemory) {
    // Built the first time a script asks for shading; a target that can't be made is only logged once
    private val shadePasses = BuiltOnce(::buildShadePasses, ShadePasses::delete)
    private var hasLoggedShadeTarget = false
    // Its apply pass that leaves the lights that are on lit, for bloom's lights
    private val shadeLightsApplyPass = BuiltOnce(::buildShadeLightsApplyPass, PrePass::delete)

    /** The passes, built on the first ask; null if they can't be built. */
    fun getPasses(): ShadePasses? = shadePasses.get()

    /** Shades the current input by [shade] through [passes]; a failed target leaves the shading out. */
    fun render(chain: PassChain, passes: ShadePasses, shade: Shade, frame: PresentFrameWrapper, isBottomScreenWide: Boolean, lights: Bloom?) {
        chain.beginPasses()
        // Without its own apply pass, the lights are shaded like the rest
        val lightsApply = if (lights != null) shadeLightsApplyPass.get() else null
        val apply = lightsApply ?: passes.apply
        val target = chain.nextTarget()
        // The depth texture over the internal scale is the top half in DS pixels, wings and margin included.
        val scale = if (frame.frameHeight > 0) frame.textureHeight / frame.frameHeight else 0
        val dsWidth = frame.topScreenWidth
        val dsHeight = frame.topScreenHeight
        val depthWidth = frame.textureWidth
        val depthHeight = dsHeight * scale
        val isReady = scale > 0 && dsWidth > 0 && passes.downsample.prepareTarget(dsWidth, dsHeight) &&
                passes.horizontal.prepareTarget(dsWidth, dsHeight) && passes.vertical.prepareTarget(dsWidth, dsHeight) &&
                target.prepare(chain.inputWidth, chain.inputHeight)
        if (!isReady) {
            if (!hasLoggedShadeTarget) {
                hasLoggedShadeTarget = true
                Log.e(TAG, "A shading target can't be made, so the shading is left out")
            }
            return
        }

        GLES30.glViewport(0, 0, dsWidth, dsHeight)
        passes.downsample.render(frame.depthTextureId, depthWidth, depthHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }
        passes.horizontal.render(passes.downsample.texture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }
        passes.vertical.render(passes.horizontal.texture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setShade(shade)
        }

        bindDepthTexture(GLES30.GL_TEXTURE1, frame.depthTextureId)
        // Nearest too, as its bytes are a depth that can't be mixed
        bindDepthTexture(GLES30.GL_TEXTURE2, passes.vertical.texture)
        GLES30.glViewport(0, 0, chain.inputWidth, chain.inputHeight)
        chain.beginRegion(chain.regions.color)
        apply.renderTo(target, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            if (lightsApply != null && lights != null) {
                it.setBloom(lights)
            }
            it.setShade(shade)
        }
        chain.endRegion()
        unbindTexture(GLES30.GL_TEXTURE1)
        unbindTexture(GLES30.GL_TEXTURE2)
        chain.inputTexture = target.texture
    }

    fun delete() {
        shadePasses.delete()
        shadeLightsApplyPass.delete()
    }

    private fun buildShadePasses(): ShadePasses? {
        val downsample = ShaderFactory.createShaderProgramOrNull(ShadeShaders.ShadeDownsamplePrePassShader)
        val horizontal = ShaderFactory.createShaderProgramOrNull(ShadeShaders.ShadeBlurHorizontalPrePassShader)
        val vertical = ShaderFactory.createShaderProgramOrNull(ShadeShaders.ShadeBlurVerticalPrePassShader)
        val apply = ShaderFactory.createShaderProgramOrNull(ShadeShaders.ShadeApplyPrePassShader)
        if (downsample != null && horizontal != null && vertical != null && apply != null) {
            return ShadePasses(
                PrePass(downsample, 1, false, gpuMemory), PrePass(horizontal, 1, false, gpuMemory), PrePass(vertical, 1, false, gpuMemory),
                PrePass(apply, 1, false, gpuMemory),
            )
        }
        // The frame is drawn unshaded rather than not at all
        Log.e(TAG, "Shading shaders failed to build, so the shading is left out")
        downsample?.delete()
        horizontal?.delete()
        vertical?.delete()
        apply?.delete()
        return null
    }

    private fun buildShadeLightsApplyPass(): PrePass? {
        val shader = ShaderFactory.createShaderProgramOrNull(ShadeShaders.ShadeApplyPrePassShader, extraDefines = listOf(LIGHTS_DEFINE))
        if (shader == null) {
            // The lights are shaded like the rest rather than the shading being left out
            Log.e(TAG, "Shading shader for lights failed to build, so the lights are shaded too")
            return null
        }
        return PrePass(shader, 1, false, gpuMemory)
    }

    // The shading's downsample and two blur passes at DS resolution, then the apply pass at the input's
    class ShadePasses(val downsample: PrePass, val horizontal: PrePass, val vertical: PrePass, val apply: PrePass) {
        fun delete() {
            downsample.delete()
            horizontal.delete()
            vertical.delete()
            apply.delete()
        }
    }
}
