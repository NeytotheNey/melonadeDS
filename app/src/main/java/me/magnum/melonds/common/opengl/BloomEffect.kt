package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.BloomShaders
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

private const val TAG = "VideoFilterPipeline"

/** A script's glow, haze and vignette, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class BloomEffect(private val gpuMemory: KotlinGpuMemory) {

    companion object {
        // The bloom's last pass without the glow, and with the haze (BloomShaders.BloomCombinePrePassShader)
        private const val NO_GLOW_DEFINE = "NO_GLOW"
        private const val HAZE_DEFINE = "HAZE"
        // Bloom bright passes for 3D-only pixels.
        private const val ONLY_3D_DEFINE = "ONLY_3D"
        // The bright pass's variants that read the frame's depth, as bits of an index into depthBrightPasses
        const val BRIGHT_ONLY_3D = 1
        const val BRIGHT_LIGHTS = 2
        private const val BRIGHT_VARIANTS = 4
        // The combine pass's variants, as bits of an index into combinePasses; -1 is no combine pass
        const val COMBINE_GLOW = 1
        const val COMBINE_HAZE = 2
        private const val COMBINE_VARIANTS = 4
        const val NO_COMBINE = -1
    }

    // Built on a script's first glow, with the depth-reading bright passes and combine variants; a failed target logs once.
    private val bloomPasses = BuiltOnce(::buildBloomPasses, BloomPasses::delete)
    private val depthBrightPasses = Array(BRIGHT_VARIANTS) { variant -> BuiltOnce({ buildDepthBrightPass(variant) }, PrePass::delete) }
    private val combinePasses = Array(COMBINE_VARIANTS) { variant -> BuiltOnce({ buildCombinePass(variant) }, PrePass::delete) }
    private var hasLoggedBloomTarget = false

    /** The glow's passes, built on the first ask; null if they can't be built. */
    fun getPasses(): BloomPasses? = bloomPasses.get()

    /** Draws [bloom] over the current input through the combine pass [variant]; failed targets drop the effect. */
    fun render(chain: PassChain, passes: BloomPasses?, depthBright: PrePass?, variant: Int, bloom: Bloom, frame: PresentFrameWrapper, isBottomScreenWide: Boolean) {
        chain.beginPasses()
        val glowTexture = if (passes != null && (variant and COMBINE_GLOW) != 0) {
            renderGlow(chain, passes, depthBright, bloom, frame, isBottomScreenWide)
        } else {
            0
        }
        val combineVariant = if (glowTexture != 0) variant else variant and COMBINE_GLOW.inv()
        // Without the glow, it's only worth a pass with the haze or the vignette
        val combine = if (combineVariant != 0 || bloom.hasVignette) getCombinePass(combineVariant) else null
        if (combine == null) {
            return
        }
        val target = chain.nextTarget()
        if (!target.prepare(chain.inputWidth, chain.inputHeight)) {
            logBloomTarget()
            return
        }

        // The glow's target is linear from when it was made, and no pass reads it with anything else
        if (glowTexture != 0) {
            GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
            GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, glowTexture)
            GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        }
        val hasHaze = (combineVariant and COMBINE_HAZE) != 0
        if (hasHaze) {
            bindDepthTexture(GLES30.GL_TEXTURE2, frame.depthTextureId)
        }
        GLES30.glViewport(0, 0, chain.inputWidth, chain.inputHeight)
        chain.beginRegion(chain.regions.output)
        // The vignette darkens towards the corners of the top screen as it's shown, so neither a guard band nor a camera that looks around moves it
        combine.renderTo(target, chain.inputTexture, chain.inputWidth, chain.inputHeight, frame.topScreenWidth, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setBloom(bloom)
            it.setShownScreen(frame)
        }
        chain.endRegion()
        if (glowTexture != 0) {
            unbindTexture(GLES30.GL_TEXTURE1)
        }
        if (hasHaze) {
            unbindTexture(GLES30.GL_TEXTURE2)
        }
        chain.inputTexture = target.texture
    }

    /** The current input's bright parts, blurred at DS-native resolution; 0 if a target can't be made. */
    private fun renderGlow(chain: PassChain, passes: BloomPasses, depthBright: PrePass?, bloom: Bloom, frame: PresentFrameWrapper, isBottomScreenWide: Boolean): Int {
        val width = frame.topScreenWidth
        val height = frame.frameHeight
        val bright = depthBright ?: passes.bright
        val isReady = width > 0 && bright.prepareTarget(width, height) && passes.horizontal.prepareTarget(width, height) &&
                passes.vertical.prepareTarget(width, height)
        if (!isReady) {
            logBloomTarget()
            return 0
        }

        GLES30.glViewport(0, 0, width, height)
        if (depthBright != null) {
            bindDepthTexture(GLES30.GL_TEXTURE1, frame.depthTextureId)
        }
        bright.render(chain.inputTexture, chain.inputWidth, chain.inputHeight, width, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) { it.setBloom(bloom) }
        if (depthBright != null) {
            unbindTexture(GLES30.GL_TEXTURE1)
        }
        passes.horizontal.render(bright.texture, width, height, width, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) { it.setBloom(bloom) }
        passes.vertical.render(passes.horizontal.texture, width, height, width, chain.inputLayout, isBottomScreenWide, chain.inputTopScreenGuard) {
            it.setBloom(bloom)
        }
        return passes.vertical.texture
    }

    /** Picks the combine variant, dropping the glow then the haze if a variant doesn't build. */
    fun pickCombineVariant(hasGlow: Boolean, hasHaze: Boolean, hasVignette: Boolean): Int {
        var variant = (if (hasGlow) COMBINE_GLOW else 0) or (if (hasHaze) COMBINE_HAZE else 0)
        if ((variant and COMBINE_GLOW) != 0 && getCombinePass(variant) == null) {
            variant = variant and COMBINE_GLOW.inv()
        }
        if ((variant and COMBINE_HAZE) != 0 && getCombinePass(variant) == null) {
            variant = variant and COMBINE_HAZE.inv()
        }
        if (variant == 0 && (!hasVignette || getCombinePass(0) == null)) {
            return NO_COMBINE
        }
        return variant
    }

    private fun logBloomTarget() {
        if (!hasLoggedBloomTarget) {
            hasLoggedBloomTarget = true
            Log.e(TAG, "A bloom target can't be made, so the bloom is left out")
        }
    }

    private fun buildBloomPasses(): BloomPasses? {
        val bright = ShaderFactory.createShaderProgramOrNull(BloomShaders.BloomBrightPrePassShader)
        val horizontal = ShaderFactory.createShaderProgramOrNull(BloomShaders.BloomBlurHorizontalPrePassShader)
        val vertical = ShaderFactory.createShaderProgramOrNull(BloomShaders.BloomBlurVerticalPrePassShader)
        if (bright != null && horizontal != null && vertical != null) {
            return BloomPasses(PrePass(bright, 1, false, gpuMemory), PrePass(horizontal, 1, false, gpuMemory), PrePass(vertical, 1, false, gpuMemory))
        }
        // The frame is drawn without the glow rather than not at all
        Log.e(TAG, "Bloom shaders failed to build, so the glow is left out")
        bright?.delete()
        horizontal?.delete()
        vertical?.delete()
        return null
    }

    /** The bright pass [variant], built on first ask; falls back to a lights-free or null variant on failure. */
    fun getDepthBrightPass(variant: Int): PrePass? {
        val pass = depthBrightPasses[variant].get()
        if (pass == null && variant == (BRIGHT_ONLY_3D or BRIGHT_LIGHTS)) {
            return getDepthBrightPass(BRIGHT_ONLY_3D)
        }
        return pass
    }

    private fun buildDepthBrightPass(variant: Int): PrePass? {
        val defines = buildList {
            if ((variant and BRIGHT_ONLY_3D) != 0) {
                add(ONLY_3D_DEFINE)
            }
            if ((variant and BRIGHT_LIGHTS) != 0) {
                add(LIGHTS_DEFINE)
            }
        }
        val shader = ShaderFactory.createShaderProgramOrNull(BloomShaders.BloomBrightPrePassShader, extraDefines = defines)
        if (shader == null) {
            Log.e(TAG, "Bloom bright shader with defines $defines failed to build, so what it adds is left out")
            return null
        }
        return PrePass(shader, 1, false, gpuMemory)
    }

    /** The combine pass [variant], built on first ask; null if it can't be built. */
    private fun getCombinePass(variant: Int): PrePass? = combinePasses[variant].get()

    private fun buildCombinePass(variant: Int): PrePass? {
        val defines = buildList {
            if ((variant and COMBINE_GLOW) == 0) {
                add(NO_GLOW_DEFINE)
            }
            if ((variant and COMBINE_HAZE) != 0) {
                add(HAZE_DEFINE)
            }
        }
        val shader = ShaderFactory.createShaderProgramOrNull(BloomShaders.BloomCombinePrePassShader, extraDefines = defines)
        if (shader == null) {
            // The frame is drawn without what this variant adds rather than not at all
            Log.e(TAG, "Bloom combine shader with defines $defines failed to build, so what it adds is left out")
            return null
        }
        return PrePass(shader, 1, false, gpuMemory)
    }

    fun delete() {
        bloomPasses.delete()
        depthBrightPasses.forEach { it.delete() }
        combinePasses.forEach { it.delete() }
    }

    // The glow's passes at DS-native resolution; a combine pass (combinePasses) adds it at the input's
    class BloomPasses(val bright: PrePass, val horizontal: PrePass, val vertical: PrePass) {
        fun delete() {
            bright.delete()
            horizontal.delete()
            vertical.delete()
        }
    }
}
