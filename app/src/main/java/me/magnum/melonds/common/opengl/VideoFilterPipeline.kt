package me.magnum.melonds.common.opengl

import android.opengl.GLES30
import android.util.Log
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.common.opengl.shaders.SmoothFilterShaders
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift

/** The textures the screen shader draws and their size in texels. */
class FilterOutput {
    // Holds only the top screen after Lua effects, and of that what the screens' quads can show
    var textureId = 0
        private set
    // The same size and layout with the bottom screen, which no Lua effect changes; textureId itself without them
    var bottomTextureId = 0
        private set
    var width = 0
        private set
    var height = 0
        private set
    // False when a pass couldn't make its target or an effect's programs are still built, so the frame is shown without it and tried again on the next draw
    var isComplete = true
        internal set

    internal fun set(textureId: Int, width: Int, height: Int, bottomTextureId: Int = textureId) {
        this.textureId = textureId
        this.bottomTextureId = bottomTextureId
        this.width = width
        this.height = height
    }
}

/** The GL objects of a [VideoFilter], used and deleted on the GL context's thread. */
class VideoFilterPipeline(private val filter: VideoFilter, private val screenColors: ScreenColors, private val effectPrograms: EffectPrograms) {

    private companion object {
        const val TAG = "VideoFilterPipeline"
        const val DEBAND_DEFINE = "DEBAND"
    }

    // The pre-pass targets, counted in the performance overlay's GPU memory, which only sees native allocations on its own
    private val gpuMemory = KotlinGpuMemory()
    // A pre-pass that fails to build is left out; a failed screen shader becomes the no-filter one.
    private var isScreenShaderFallback = false
    val screenShader: Shader = ShaderFactory.createScreenShaderProgram(filter.screenShader, screenColors) { isScreenShaderFallback = true }
    // With VideoFilter.deband, the deband pre-pass, which runs before the filter's own unless the screen shader does it.
    private val debandPass = if (filter.deband) {
        ShaderFactory.createShaderProgramOrNull(SmoothFilterShaders.DebandPrePassShader)?.let { PrePass(it, 1, false, gpuMemory) }
    } else {
        null
    }
    private val prePasses = filter.prePasses.mapNotNull { prePass ->
        ShaderFactory.createShaderProgramOrNull(prePass.source)?.let { PrePass(it, prePass.scale, prePass.nativeResolutionOnly, gpuMemory) }
    }
    // The filter's passes write the shared targets unless one scales, which would make the two targets change size every frame
    private val isFilterOnSharedTargets = prePasses.all { it.scale == 1 }

    // Screen shader with DEBAND defined, built on first fold; null if it fails, which keeps the pre-pass.
    private val debandScreenShader = BuiltOnce({
        ShaderFactory.createShaderProgramOrNull(filter.screenShader, screenColors, listOf(DEBAND_DEFINE)).also {
            if (it == null) {
                Log.e(TAG, "The deband screen shader failed to build, so deband stays a pre-pass")
            }
        }
    }, Shader::delete)

    /** Whether deband can run in the screen shader instead of the pre-pass; reads state only. */
    val canFoldDeband: Boolean
        get() = debandPass != null && filter.canFoldDeband && !isScreenShaderFallback && !debandScreenShader.hasFailed

    /** The screen shader with deband, built on first ask; null if it fails; ask before [renderPrePasses]. */
    fun getDebandScreenShader(): Shader? = debandScreenShader.get()

    // comp1x frames use the 1x shader for the no-filter case, else the expand pass; both are built on demand.
    private val isNoFilter = filter.screenShader === ScreenShaders.NoFilterShader && debandPass == null && prePasses.isEmpty()
    private val comp1x = Comp1xExpander(screenColors, gpuMemory)
    /** Whether the 1x shader draws the same as the full frame: only the no-filter shader, no pre-pass. */
    val canDrawHalvesAt1x: Boolean
        get() = isNoFilter && !comp1x.hasHalvesAt1xShaderFailed

    /** The no-filter shader for frames with screens at 1x, built on first ask; null if it fails. */
    fun getHalvesAt1xShader(): Shader? = comp1x.getHalvesAt1xShader()

    /** Binds the 1x shader's coordinate textures on units 1 and 2 for a [width] x [height] frame. */
    fun bindHalvesAt1xCoordinates(width: Int, height: Int) {
        comp1x.bindHalvesAt1xCoordinates(width, height)
    }

    // The scripts' effects, whose programs are only built once one asks for them
    private val tiltShiftEffect = TiltShiftEffect(effectPrograms, gpuMemory)
    private val bloomEffect = BloomEffect(effectPrograms, gpuMemory)
    private val depthOfFieldEffect = DepthOfFieldEffect(effectPrograms, gpuMemory)
    private val shadeEffect = ShadeEffect(effectPrograms, gpuMemory)
    private val sunEffect = SunEffect(effectPrograms, gpuMemory)

    // Returned by renderPrePasses(), reused so that no garbage is created on every frame
    private val output = FilterOutput()

    // The passes' running input, their quad and the GL state saved around them
    private val chain = PassChain(gpuMemory)

    // Frame that the pre-pass textures currently hold, since frame pacing often presents the same frame more than once
    private var lastFrameTextureId = 0
    private var lastFrameSequence = 0L
    private var lastFrameWidth = 0
    private var lastFrameHeight = 0
    // Swapping the screens changes which half's sides the passes keep, so the same frame is filtered again
    private var lastFrameBottomScreenWide = false
    // The passes leave out what isn't shown, and without the camera's window the same frame shows another part
    private var lastFrameGuard = FrameGuard.NONE
    // The vignette goes with the camera's window, which also moves over the same frame
    private var lastFrameWindow: WideWindow? = null
    // A fade changes the blur without a new frame (and scripts can stop it while paused), so the same frame is filtered again
    private var lastFrameTiltShift: TiltShift? = null
    private var lastFrameBloom: Bloom? = null
    private var lastFrameDepthOfField: DepthOfField? = null
    private var lastFrameShade: Shade? = null
    private var lastFrameSun: Sun? = null
    private var lastFrameDepthTextureId = 0
    // Whether the deband pre-pass ran for that frame, since the screen shader can take it over (or hand it back) on the same frame
    private var lastFrameRanDeband = false
    // EffectPrograms.finishedBuilds then, as a program that got ready since can change what the same frame is drawn with
    private var lastFrameFinishedBuilds = 0
    // What renderPrePasses() returned for that frame
    private var lastOutputTextureId = 0
    private var lastOutputBottomTextureId = 0
    private var lastOutputWidth = 0
    private var lastOutputHeight = 0

    /** Runs pre-passes, then shade, sun, depth of field, bloom, tilt-shift; returns the texture to draw. */
    fun renderPrePasses(
        frame: PresentFrameWrapper,
        isBottomScreenWide: Boolean,
        tiltShift: TiltShift?,
        bloom: Bloom?,
        depthOfField: DepthOfField?,
        shade: Shade?,
        sun: Sun?,
        foldDeband: Boolean = false,
    ): FilterOutput {
        output.set(frame.textureId, frame.textureWidth, frame.textureHeight)
        output.isComplete = true

        if (!frame.isValidFrame) {
            // Cleared on the invalid frame between sessions, since a new session can reuse texture names and focus.
            lastFrameSequence = 0L
            comp1x.forgetFrame()
            depthOfFieldEffect.markFocusStale()
            return output
        }

        // comp1x frames the 1x shader can't draw are expanded to the full frame first.
        val frameTextureId = if (frame.halvesAt1x != 0) comp1x.expand(chain, frame, output) else frame.textureId
        output.set(frameTextureId, frame.textureWidth, frame.textureHeight)

        // Everything the frame wants is asked for here, before the same frame is told below; what's still built is left out
        effectPrograms.isPending = false
        val tiltShiftChoice = pickTiltShiftPasses(tiltShift, effectPrograms)
        val tiltShiftPasses = if (tiltShiftChoice == TiltShiftChoice.BLUR) tiltShiftEffect.getPasses() else null
        val tiltShiftColorPass = if (tiltShiftChoice == TiltShiftChoice.COLOR) tiltShiftEffect.getColorPass() else null
        val hasDepth = frame.depthTextureId != 0
        val bloomChoice = bloomEffect.choice
        bloomChoice.pick(bloom, hasDepth, frame.isDepthPending)
        // While the glow takes the lights, the shading and the sun shadows leave the ones that are on lit
        val lights = if (bloom != null && bloomChoice.hasGlow && bloom.hasLights && hasDepth) bloom else null
        val depthOfFieldPasses = if (depthOfField != null && !depthOfField.isOff && hasDepth) depthOfFieldEffect.getPasses() else null
        if (depthOfFieldPasses == null) {
            // The focus it held is from before the depth of field stopped, so turning it back on starts fresh
            depthOfFieldEffect.markFocusStale()
        }
        val shadePasses = if (shade != null && !shade.isOff && hasDepth) shadeEffect.getPasses() else null
        val shadeLightsApply = if (shadePasses != null && lights != null) shadeEffect.getLightsApplyPass() else null
        // Without a camera (Compute, Software, W-buffered or orthographic scenes) there's nothing to march with
        val sunPasses = if (sun != null && !sun.isOff && hasDepth && frame.isDepthCameraValid) sunEffect.getPasses() else null
        val sunLightsApply = if (sunPasses != null && lights != null) sunEffect.getLightsApplyPass() else null
        if (effectPrograms.isPending) {
            output.isComplete = false
        }
        val runsDeband = debandPass != null && !foldDeband
        val hasLuaPasses = tiltShiftPasses != null || tiltShiftColorPass != null || bloomChoice.combine != NO_COMBINE || depthOfFieldPasses != null ||
                shadePasses != null || sunPasses != null
        if (!runsDeband && prePasses.isEmpty() && !hasLuaPasses) {
            return output
        }

        val width = frame.textureWidth
        val height = frame.textureHeight
        if (width <= 0 || height <= 0) {
            return output
        }

        val appliedTiltShift = if (tiltShiftPasses != null || tiltShiftColorPass != null) tiltShift else null
        val appliedBloom = if (bloomChoice.combine != NO_COMBINE) bloom else null
        val appliedDepthOfField = if (depthOfFieldPasses != null) depthOfField else null
        val appliedShade = if (shadePasses != null) shade else null
        val appliedSun = if (sunPasses != null) sun else null
        val usesDepth = depthOfFieldPasses != null || bloomChoice.bright != 0 || bloomChoice.hasHaze || shadePasses != null || sunPasses != null
        val depthTextureId = if (usesDepth) {
            frame.depthTextureId
        } else {
            0
        }
        val isSameFrame = frame.frameSequence != 0L && frame.frameSequence == lastFrameSequence && frame.textureId == lastFrameTextureId &&
                width == lastFrameWidth && height == lastFrameHeight && isBottomScreenWide == lastFrameBottomScreenWide &&
                appliedTiltShift == lastFrameTiltShift && appliedBloom == lastFrameBloom && appliedDepthOfField == lastFrameDepthOfField &&
                appliedShade == lastFrameShade && appliedSun == lastFrameSun && depthTextureId == lastFrameDepthTextureId &&
                effectPrograms.finishedBuilds == lastFrameFinishedBuilds && runsDeband == lastFrameRanDeband && frame.topScreenGuard == lastFrameGuard &&
                (appliedBloom?.hasVignette != true || frame.wideWindow == lastFrameWindow)
        if (isSameFrame) {
            output.set(lastOutputTextureId, lastOutputWidth, lastOutputHeight, lastOutputBottomTextureId)
            return output
        }

        // The width can't tell, since widescreen makes the frame wider without upscaling it
        val isUpscaled = height > frame.frameHeight
        chain.inputTexture = frameTextureId
        chain.inputWidth = width
        chain.inputHeight = height
        chain.inputLayout = frame.layout
        chain.inputTopScreenGuard = frame.nativeGuard
        chain.isStateSaved = false
        chain.bottomTexture = 0
        val regions = chain.regions
        // The glow, which blurs in DS pixels, and the tilt-shift read far around what they draw
        val isTopScreenWhole = bloomChoice.hasGlow || tiltShiftPasses != null || tiltShiftColorPass != null
        val blurRadius = appliedDepthOfField?.appliedRadius ?: 0f
        // A filter that scales (MMPX) has targets of its own size and draws them whole
        val isFilterCropped = hasLuaPasses && isFilterOnSharedTargets
        if (isFilterCropped) {
            regions.update(frame, width, height, isBottomScreenWide, isTopScreenWhole, blurRadius, prePasses.size)
        }
        val filterTop = if (isFilterCropped) regions.filterTop else null
        val filterBottom = if (isFilterCropped) regions.filterBottom else null
        var isComplete = true
        if (runsDeband) {
            isComplete = chain.renderPass(debandPass, frame.topScreenWidth, isBottomScreenWide, null, isFilterOnSharedTargets, filterTop, filterBottom)
        }
        // Indexed so that no iterator is created on every frame
        for (i in prePasses.indices) {
            if (!isComplete) {
                break
            }
            val pass = prePasses[i]
            if (pass.nativeResolutionOnly && isUpscaled) {
                continue
            }

            if (!chain.renderPass(pass, frame.topScreenWidth, isBottomScreenWide, null, isFilterOnSharedTargets, filterTop, filterBottom)) {
                isComplete = false
                break
            }
        }
        if (hasLuaPasses && !isFilterCropped) {
            regions.update(frame, chain.inputWidth, chain.inputHeight, isBottomScreenWide, isTopScreenWhole, blurRadius, 0)
        }
        chain.bottomTexture = chain.inputTexture

        if (isComplete && shadePasses != null && appliedShade != null) {
            shadeEffect.render(chain, shadePasses, appliedShade, frame, isBottomScreenWide, lights, shadeLightsApply)
        }
        if (isComplete && sunPasses != null && appliedSun != null) {
            sunEffect.render(chain, sunPasses, appliedSun, frame, isBottomScreenWide, lights, sunLightsApply)
        }
        if (isComplete && depthOfFieldPasses != null && appliedDepthOfField != null) {
            isComplete = depthOfFieldEffect.render(chain, depthOfFieldPasses, appliedDepthOfField, frame, isBottomScreenWide)
        }
        if (isComplete && appliedBloom != null) {
            bloomEffect.render(chain, appliedBloom, frame, isBottomScreenWide)
        }
        if (isComplete && tiltShiftPasses != null) {
            isComplete = chain.renderPass(tiltShiftPasses.horizontal, frame.topScreenWidth, isBottomScreenWide, appliedTiltShift, true, regions.output) &&
                    chain.renderPass(tiltShiftPasses.vertical, frame.topScreenWidth, isBottomScreenWide, appliedTiltShift, true, regions.output)
        } else if (isComplete && tiltShiftColorPass != null) {
            isComplete = chain.renderPass(tiltShiftColorPass, frame.topScreenWidth, isBottomScreenWide, appliedTiltShift, true, regions.output)
        }

        if (chain.isStateSaved) {
            chain.restoreState()
        }

        if (!isComplete) {
            // Draw the frame without the pre-passes rather than nothing
            lastFrameSequence = 0L
            output.isComplete = false
            return output
        }

        lastFrameTextureId = frame.textureId
        lastFrameSequence = frame.frameSequence
        lastFrameWidth = width
        lastFrameHeight = height
        lastFrameBottomScreenWide = isBottomScreenWide
        lastFrameGuard = frame.topScreenGuard
        lastFrameWindow = frame.wideWindow
        lastFrameTiltShift = appliedTiltShift
        lastFrameBloom = appliedBloom
        lastFrameDepthOfField = appliedDepthOfField
        lastFrameShade = appliedShade
        lastFrameSun = appliedSun
        lastFrameDepthTextureId = depthTextureId
        lastFrameRanDeband = runsDeband
        lastFrameFinishedBuilds = effectPrograms.finishedBuilds
        lastOutputTextureId = chain.inputTexture
        lastOutputBottomTextureId = chain.bottomTexture
        lastOutputWidth = chain.inputWidth
        lastOutputHeight = chain.inputHeight
        output.set(chain.inputTexture, chain.inputWidth, chain.inputHeight, chain.bottomTexture)
        return output
    }

    /** For a frame drawn from another pipeline's output: the depth of field focus held here is then old, so it starts afresh on the next run. */
    fun markFocusStale() {
        depthOfFieldEffect.markFocusStale()
    }

    /** Takes the pre-pass targets out of the GPU memory count when [delete] can't run (no context current). */
    fun forgetGpuMemory() {
        gpuMemory.forget()
    }

    /** Leaves [effectPrograms], which outlive the filter. */
    fun delete() {
        screenShader.delete()
        comp1x.delete()
        debandScreenShader.delete()
        debandPass?.delete()
        prePasses.forEach { it.delete() }
        bloomEffect.delete()
        depthOfFieldEffect.delete()
        shadeEffect.delete()
        sunEffect.delete()
        chain.delete()
    }
}
