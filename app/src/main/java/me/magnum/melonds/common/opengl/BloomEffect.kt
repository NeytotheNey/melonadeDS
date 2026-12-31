package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

private const val TAG = "VideoFilterPipeline"

/** A script's glow, haze and vignette, one of [VideoFilterPipeline]'s effects; GL thread only. */
internal class BloomEffect(programs: EffectPrograms, gpuMemory: KotlinGpuMemory) {

    /** The variants to draw with, picked before [render]. */
    val choice = BloomChoice(programs)
    private val bloomPasses = EffectPasses(programs, ProgramSet.BLOOM, { BloomPasses(it, gpuMemory) }, BloomPasses::deleteTargets)
    // By the variant's bits; the bright pass without depth is bloomPasses' own
    private val depthBrightPasses = BRIGHT_SETS.map { set -> EffectPasses(programs, set, { PrePass(it.single(), 1, false, gpuMemory) }, PrePass::deleteTarget) }
    private val combinePasses = COMBINE_SETS.map { set -> EffectPasses(programs, set, { PrePass(it.single(), 1, false, gpuMemory) }) }
    // A target that can't be made is only logged once
    private var hasLoggedBloomTarget = false

    /** Draws [bloom] over the current input through the passes of [choice]; failed targets drop the effect. */
    fun render(chain: PassChain, bloom: Bloom, frame: PresentFrameWrapper, isBottomScreenWide: Boolean) {
        chain.beginPasses()
        val passes = if (choice.hasGlow) bloomPasses.get() else null
        val glowTexture = if (passes != null) renderGlow(chain, passes, bloom, frame, isBottomScreenWide) else 0
        // Without the glow, it's only worth a pass with the haze or the vignette
        val combine = if (glowTexture != 0 || choice.hasHaze || bloom.hasVignette) combinePasses[choice.combine].get() else null
        if (combine == null) {
            return
        }
        val target = chain.nextTarget()
        if (!target.prepare(chain.inputWidth, chain.inputHeight)) {
            logBloomTarget()
            return
        }

        // The glow's target is linear from when it was made, and no pass reads it with anything else
        GLES30.glActiveTexture(GLES30.GL_TEXTURE1)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, glowTexture)
        // With no texture a variant that has the glow or the haze too reads black, which adds nothing
        unbindTexture(GLES30.GL_TEXTURE2)
        if (choice.hasHaze) {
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
        unbindTexture(GLES30.GL_TEXTURE1)
        unbindTexture(GLES30.GL_TEXTURE2)
        chain.inputTexture = target.texture
    }

    /** The current input's bright parts, blurred at DS-native resolution; 0 if a target can't be made. */
    private fun renderGlow(chain: PassChain, passes: BloomPasses, bloom: Bloom, frame: PresentFrameWrapper, isBottomScreenWide: Boolean): Int {
        val width = frame.topScreenWidth
        val height = frame.frameHeight
        val depthBright = if (choice.bright != 0) depthBrightPasses[choice.bright].get() else null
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

    private fun logBloomTarget() {
        if (!hasLoggedBloomTarget) {
            hasLoggedBloomTarget = true
            Log.e(TAG, "A bloom target can't be made, so the bloom is left out")
        }
    }

    fun delete() {
        bloomPasses.delete()
        depthBrightPasses.forEach { it.delete() }
    }

    // The glow's passes at DS-native resolution; a combine pass (combinePasses) adds it at the input's
    class BloomPasses(programs: List<Shader>, gpuMemory: KotlinGpuMemory) {
        val bright = PrePass(programs[0], 1, false, gpuMemory)
        val horizontal = PrePass(programs[1], 1, false, gpuMemory)
        val vertical = PrePass(programs[2], 1, false, gpuMemory)

        fun deleteTargets() {
            bright.deleteTarget()
            horizontal.deleteTarget()
            vertical.deleteTarget()
        }
    }
}
