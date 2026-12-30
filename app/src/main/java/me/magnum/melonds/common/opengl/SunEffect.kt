package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.opengl.Matrix
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.SunShaders
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DEPTH_CAMERA_PROJECTION
import me.magnum.melonds.domain.model.render.DEPTH_CAMERA_VIEWPORT
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Sun

private const val TAG = "VideoFilterPipeline"

/** A script's sun shadows, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class SunEffect(private val gpuMemory: KotlinGpuMemory) {
    // Built the first time a script asks for sun shadows, and the camera they're marched with, filled for each new frame
    private val sunPasses = BuiltOnce(::buildSunPasses, SunPasses::delete)
    private var hasLoggedSunTarget = false
    private val sunCamera = SunCamera()
    // Its apply pass that leaves the lights that are on lit, for bloom's lights
    private val sunLightsApplyPass = BuiltOnce(::buildSunLightsApplyPass, PrePass::delete)

    /** The passes, built on the first ask; null if they can't be built. */
    fun getPasses(): SunPasses? = sunPasses.get()

    /** Shadows the current input by [sun] through [passes]; a failed target or camera leaves it out. */
    fun render(chain: PassChain, passes: SunPasses, sun: Sun, frame: PresentFrameWrapper, isBottomScreenWide: Boolean, lights: Bloom?) {
        chain.beginPasses()
        // Without its own apply pass, the lights are shadowed like the rest
        val lightsApply = if (lights != null) sunLightsApplyPass.get() else null
        val apply = lightsApply ?: passes.apply
        val target = chain.nextTarget()
        // The depth texture's size at the internal scale, as for the shading
        val scale = if (frame.frameHeight > 0) frame.textureHeight / frame.frameHeight else 0
        val dsWidth = frame.topScreenWidth
        val dsHeight = frame.topScreenHeight
        val depthWidth = frame.textureWidth
        val depthHeight = dsHeight * scale
        // The blur's taps go out to the softness in whole DS pixels, so under 1 it has none
        val hasSoftness = sun.softness >= 1f
        val isReady = scale > 0 && dsWidth > 0 && sunCamera.set(frame) && passes.march.prepareTarget(dsWidth, dsHeight) &&
                (!hasSoftness || passes.horizontal.prepareTarget(dsWidth, dsHeight) && passes.vertical.prepareTarget(dsWidth, dsHeight)) &&
                target.prepare(chain.inputWidth, chain.inputHeight)
        if (!isReady) {
            if (!hasLoggedSunTarget) {
                hasLoggedSunTarget = true
                Log.e(TAG, "A sun shadow target can't be made or the camera can't be inverted, so the shadows are left out")
            }
            return
        }

        val regions = chain.regions
        regions.updateSun(frame, chain.inputWidth, chain.inputHeight, if (hasSoftness) sun.softness else 0f)
        GLES30.glViewport(0, 0, dsWidth, dsHeight)
        chain.beginRegion(regions.sunMarch)
        passes.march.render(frame.depthTextureId, depthWidth, depthHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setSun(sun, sunCamera.projection, sunCamera.inverse, sunCamera.viewport)
        }
        var shadowTexture = passes.march.texture
        if (hasSoftness) {
            chain.beginRegion(regions.sunBlurRows)
            passes.horizontal.render(shadowTexture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
                it.setSun(sun, sunCamera.projection, sunCamera.inverse, sunCamera.viewport)
            }
            chain.beginRegion(regions.sunMask)
            passes.vertical.render(passes.horizontal.texture, dsWidth, dsHeight, dsWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
                it.setSun(sun, sunCamera.projection, sunCamera.inverse, sunCamera.viewport)
            }
            shadowTexture = passes.vertical.texture
        }

        bindDepthTexture(GLES30.GL_TEXTURE1, frame.depthTextureId)
        // Nearest too, as its RGB is a depth that can't be mixed
        bindDepthTexture(GLES30.GL_TEXTURE2, shadowTexture)
        GLES30.glViewport(0, 0, chain.inputWidth, chain.inputHeight)
        chain.beginRegion(regions.color)
        apply.renderTo(target, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            if (lightsApply != null && lights != null) {
                it.setBloom(lights)
            }
            it.setSun(sun, sunCamera.projection, sunCamera.inverse, sunCamera.viewport)
        }
        chain.endRegion()
        unbindTexture(GLES30.GL_TEXTURE1)
        unbindTexture(GLES30.GL_TEXTURE2)
        chain.inputTexture = target.texture
    }

    fun delete() {
        sunPasses.delete()
        sunLightsApplyPass.delete()
    }

    private fun buildSunPasses(): SunPasses? {
        val march = ShaderFactory.createShaderProgramOrNull(SunShaders.SunMarchPrePassShader)
        val horizontal = ShaderFactory.createShaderProgramOrNull(SunShaders.SunBlurHorizontalPrePassShader)
        val vertical = ShaderFactory.createShaderProgramOrNull(SunShaders.SunBlurVerticalPrePassShader)
        val apply = ShaderFactory.createShaderProgramOrNull(SunShaders.SunApplyPrePassShader)
        if (march != null && horizontal != null && vertical != null && apply != null) {
            return SunPasses(
                PrePass(march, 1, false, gpuMemory), PrePass(horizontal, 1, false, gpuMemory), PrePass(vertical, 1, false, gpuMemory),
                PrePass(apply, 1, false, gpuMemory),
            )
        }
        // The frame is drawn without shadows rather than not at all
        Log.e(TAG, "Sun shadow shaders failed to build, so the shadows are left out")
        march?.delete()
        horizontal?.delete()
        vertical?.delete()
        apply?.delete()
        return null
    }

    private fun buildSunLightsApplyPass(): PrePass? {
        val shader = ShaderFactory.createShaderProgramOrNull(SunShaders.SunApplyPrePassShader, extraDefines = listOf(LIGHTS_DEFINE))
        if (shader == null) {
            // The lights are shadowed like the rest rather than the shadows being left out
            Log.e(TAG, "Sun shadow shader for lights failed to build, so the lights are shadowed too")
            return null
        }
        return PrePass(shader, 1, false, gpuMemory)
    }

    // The sun shadows' march and two softening passes at DS resolution, then the apply pass at the input's
    class SunPasses(val march: PrePass, val horizontal: PrePass, val vertical: PrePass, val apply: PrePass) {
        fun delete() {
            march.delete()
            horizontal.delete()
            vertical.delete()
            apply.delete()
        }
    }

    // The frame's depth camera as the sun shadows' passes take it (Shader.setSun), allocated once and filled for each new frame
    private class SunCamera {
        val projection = FloatArray(16)
        val inverse = FloatArray(16)
        val viewport = FloatArray(4)

        /** Takes [frame]'s depth camera in DS pixels of the top half; false if the viewport or projection is unusable. */
        fun set(frame: PresentFrameWrapper): Boolean {
            val camera = frame.depthCamera
            camera.copyInto(projection, 0, DEPTH_CAMERA_PROJECTION, DEPTH_CAMERA_PROJECTION + 16)
            viewport[0] = camera[DEPTH_CAMERA_VIEWPORT] + frame.nativeLeft
            viewport[1] = camera[DEPTH_CAMERA_VIEWPORT + 1] + frame.nativeTop
            viewport[2] = camera[DEPTH_CAMERA_VIEWPORT + 2]
            viewport[3] = camera[DEPTH_CAMERA_VIEWPORT + 3]
            return viewport[2] > 0f && viewport[3] > 0f && Matrix.invertM(inverse, 0, projection, 0)
        }
    }
}
