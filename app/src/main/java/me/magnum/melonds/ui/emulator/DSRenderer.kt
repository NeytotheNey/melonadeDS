package me.magnum.melonds.ui.emulator

import android.content.Context
import android.opengl.EGL14
import android.opengl.EGLContext
import android.opengl.GLES30
import me.magnum.melonds.common.opengl.BottomDraw
import me.magnum.melonds.common.opengl.EffectPrograms
import me.magnum.melonds.common.opengl.FilterOutput
import me.magnum.melonds.common.opengl.PrePassInputs
import me.magnum.melonds.common.opengl.Shader
import me.magnum.melonds.common.opengl.ScreenColors
import me.magnum.melonds.common.opengl.ShaderFactory
import me.magnum.melonds.common.opengl.SharedPrePassOutput
import me.magnum.melonds.common.opengl.VideoFilterPipeline
import me.magnum.melonds.common.opengl.VideoFilterShaderProvider
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.common.opengl.shouldFoldDeband
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.VideoFiltering
import me.magnum.melonds.domain.model.camera.WideWindow
import me.magnum.melonds.domain.model.layout.OverlayDrawing
import me.magnum.melonds.domain.model.layout.getOneScreenDrawing
import me.magnum.melonds.domain.model.layout.getScreensDrawing
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameTextureLayout
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.diagnostics.LogTags
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration
import me.magnum.melonds.ui.emulator.render.BackgroundLayer
import me.magnum.melonds.ui.emulator.render.DrawnPictures
import me.magnum.melonds.ui.emulator.render.EmulatorRenderer
import me.magnum.melonds.ui.emulator.render.FrontTimer
import me.magnum.melonds.ui.emulator.render.ScreenShadowLayer
import me.magnum.melonds.ui.emulator.render.SkipScreenCheck
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.ceil
import java.nio.FloatBuffer

// Screen and shadow vertices: position (2), UVs or distance outside the screen (2) and alpha (1)
internal const val FLOATS_PER_VERTEX = 5
private const val VERTICES_PER_SCREEN = 6
// Both screens and their Lua drawings
private const val MAX_SCREEN_VERTEX_FLOATS = 4 * VERTICES_PER_SCREEN * FLOATS_PER_VERTEX

// The screens' draw orders (DSRenderer.screenQuadScreens), shared so that picking one allocates nothing
private val SCREENS_NONE = IntArray(0)
private val SCREENS_TOP = intArrayOf(OVERLAY_SCREEN_TOP)
private val SCREENS_BOTTOM = intArrayOf(OVERLAY_SCREEN_BOTTOM)
private val SCREENS_TOP_THEN_BOTTOM = intArrayOf(OVERLAY_SCREEN_TOP, OVERLAY_SCREEN_BOTTOM)
private val SCREENS_BOTTOM_THEN_TOP = intArrayOf(OVERLAY_SCREEN_BOTTOM, OVERLAY_SCREEN_TOP)

class DSRenderer(context: Context) : EmulatorRenderer {

    private val configurationLock = Any()
    private var rendererConfiguration: RuntimeRendererConfiguration? = null
    private var mustUpdateConfiguration = false

    private val backgroundLayer = BackgroundLayer(context)
    private val screenShadowLayer = ScreenShadowLayer()

    private var screenFilter: VideoFilterPipeline? = null
    // Settings the screen filter was built with, so it's only rebuilt when they change; GL thread only
    private var screenFilterFiltering: VideoFiltering? = null
    private var screenFilterScreenColors = ScreenColors.NONE
    private var screenFilterDeband = false
    private var mustRebuildScreenFilter = true
    // The present's pre-pass output that FrameRenderCoordinator's surfaces share (set on the main thread, read on the GL thread), and this renderer's inputs to it (GL thread only)
    @Volatile
    private var sharedPrePassOutput: SharedPrePassOutput? = null
    private val prePassInputs = PrePassInputs()
    // Set on the main thread before the first frame
    @Volatile
    private lateinit var effectPrograms: EffectPrograms
    // Runs after each change to what this renderer draws (FrameRenderCoordinator.requestRedraw), on the changing thread
    @Volatile
    private var redrawListener: Runnable? = null
    // The blur scripts want, or null for none; here rather than in the screen filter, which is rebuilt when the player's filter changes
    @Volatile
    var tiltShift: TiltShift? = null
        set(value) {
            field = value
            redrawListener?.run()
        }
    // The same for the bloom and vignette, null for neither
    @Volatile
    var bloom: Bloom? = null
        set(value) {
            field = value
            redrawListener?.run()
        }
    // The same for the depth of field, null for none
    @Volatile
    var depthOfField: DepthOfField? = null
        set(value) {
            field = value
            redrawListener?.run()
        }
    // The same for the shading, null for none
    @Volatile
    var shade: Shade? = null
        set(value) {
            field = value
            redrawListener?.run()
        }
    // The same for the sun shadows, null for none
    @Volatile
    var sun: Sun? = null
        set(value) {
            field = value
            redrawListener?.run()
        }
    private lateinit var overlayShader: Shader
    // Whether the shaders above exist; program names are shared with the emulator's context, so deleting one twice could free a reused name
    private var areShadersCreated = false
    // The context the GL objects were made in, as the vertex arrays and timer queries aren't shared; GL thread only
    private var glObjectsContext: EGLContext? = null

    private var screensVbo = 0
    private var screensVao = 0
    private var screenIndices = 0
    // Output cap: the largest need of the screens the quads were built for; GL thread only
    private var screensOutputScaleNeed = 0
    // Surface pixels the screen quads cover (their draw rects inside the surface, summed), for shouldFoldDeband; GL thread only
    private var screensDrawnPixels = 0L
    override val bottomDraw = BottomDraw()
    private val ownBottomDraws = listOf(bottomDraw)
    // debug.melonade.debandfold (default 1) read per game, and the screens the logged DEBANDFOLD line had; GL thread only
    private var isDebandFoldOn = false
    // debug.melonade.gltimers (any non-zero value): the FRONTTIME and PASSTIME lines, see FrontTimer; GL thread only
    private var isFrontTimeOn = false
    private val frontTimer = FrontTimer()
    private var switchesGeneration = -1
    private var loggedScreensToDeband = 0
    // debug.melonade.skiprepeat (default 1) read per game; drawnFrameSequence is what the last draw showed, 0 for nothing; GL thread only
    private var isSkipRepeatOn = false
    private var drawnFrameSequence = 0L
    private var drawnTextureId = 0
    private var drawnTiltShift: TiltShift? = null
    private var drawnBloom: Bloom? = null
    private var drawnDepthOfField: DepthOfField? = null
    private var drawnShade: Shade? = null
    private var drawnSun: Sun? = null
    // debug.melonade.skipscreen (default 1, 2 checks) read per game: skips a new frame whose shown screens have the last draw's pictures; GL thread only
    private var skipScreenMode = 0
    private val drawnPictures = DrawnPictures()
    private var skipScreenCheck: SkipScreenCheck? = null
    private var screenQuadScreens = SCREENS_NONE
    // OVERLAY_SCREEN_* bitmask of screens currently shown by this renderer; GL thread only
    private var screensShownMask = OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM
    // Reused for every quad rebuild, which happens every frame while the camera's window moves; GL thread only
    private val screenVertexBuffer: FloatBuffer = ByteBuffer.allocateDirect(MAX_SCREEN_VERTEX_FLOATS * Float.SIZE_BYTES)
        .order(ByteOrder.nativeOrder())
        .asFloatBuffer()
    // Whether screensVbo has its storage yet (it's made again with the GL objects)
    private var isScreensVboAllocated = false
    // Top-screen width of the frame the quads were built for; GL thread only
    private var frameTopScreenWidth = SCREEN_WIDTH
    // The sun shadows' guard band of that frame (PresentFrameWrapper.topScreenGuard), which the quads leave out; GL thread only
    private var frameTopScreenGuard = FrameGuard.NONE
    // The top screen's width as shown, without the guard band, for touch placement; GL thread writes, touch reads
    @Volatile
    var frameShownTopScreenWidth = SCREEN_WIDTH
        private set
    // The frame rows the quads were built for, taller by the camera's margin; GL thread writes, the layout view reads
    @Volatile
    var frameLayout = FrameTextureLayout(0)
        private set
    // The WideMelon camera's window the quads were built for, null without one; GL thread writes, touch input reads
    @Volatile
    var frameWideWindow: WideWindow? = null
        private set

    private var topScreenRect: Rect? = null
    private var bottomScreenRect: Rect? = null
    private var topAlpha: Float = 1f
    private var bottomAlpha: Float = 1f
    private var topOnTop: Boolean = false
    private var bottomOnTop: Boolean = false
    // Whether the layout is a wide one (LayoutConfiguration.isWide), whose top rects are placed by the player for each variant
    private var isWideLayout: Boolean = false
    // Whether the screens are swapped, so bottomScreenRect is the layout's top rect and the bottom screen is the one drawn wide
    private var areScreensSwapped: Boolean = false
    // areScreensSwapped as it was when the quads were built, given to the filters so they keep the same screen's sides; GL thread only
    private var isBottomScreenWideInQuads = false

    private var width = 0f
    private var height = 0f

    override fun updateRendererConfiguration(newRendererConfiguration: RuntimeRendererConfiguration?) {
        synchronized(configurationLock) {
            rendererConfiguration = newRendererConfiguration
            mustUpdateConfiguration = true
        }
        redrawListener?.run()
    }

    override fun setRedrawListener(listener: Runnable) {
        redrawListener = listener
    }

    override fun setSharedPrePassOutput(shared: SharedPrePassOutput) {
        sharedPrePassOutput = shared
    }

    override fun setEffectPrograms(programs: EffectPrograms) {
        effectPrograms = programs
    }

    fun updateScreenAreas(
        topScreenRect: Rect?,
        bottomScreenRect: Rect?,
        topAlpha: Float,
        bottomAlpha: Float,
        topOnTop: Boolean,
        bottomOnTop: Boolean,
        isWideLayout: Boolean,
        areScreensSwapped: Boolean,
    ) {
        synchronized(configurationLock) {
            // A layout pass of the presentation calls this with the same areas, as when a menu shows over them
            if (topScreenRect == this.topScreenRect && bottomScreenRect == this.bottomScreenRect && topAlpha == this.topAlpha &&
                bottomAlpha == this.bottomAlpha && topOnTop == this.topOnTop && bottomOnTop == this.bottomOnTop &&
                isWideLayout == this.isWideLayout && areScreensSwapped == this.areScreensSwapped) {
                return
            }
            this.topScreenRect = topScreenRect
            this.bottomScreenRect = bottomScreenRect
            this.topAlpha = topAlpha
            this.bottomAlpha = bottomAlpha
            this.topOnTop = topOnTop
            this.bottomOnTop = bottomOnTop
            this.isWideLayout = isWideLayout
            this.areScreensSwapped = areScreensSwapped
            mustUpdateConfiguration = true
        }
        redrawListener?.run()
    }

    fun setBackground(background: RuntimeBackground) {
        if (backgroundLayer.setBackground(background)) {
            redrawListener?.run()
        }
    }

    override fun onSurfaceCreated() {
        GLES30.glClearColor(0f, 0f, 0f, 1f)
        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT or GLES30.GL_DEPTH_BUFFER_BIT)
        GLES30.glDisable(GLES30.GL_CULL_FACE)

        // Called again for each new window surface (each activity start); the objects outlive the surface, and onSurfaceChanged() follows
        if (areShadersCreated && EGL14.eglGetCurrentContext() == glObjectsContext) {
            return
        }

        // Another context's objects (or none): free what an earlier call created
        deleteGlObjects()
        glObjectsContext = EGL14.eglGetCurrentContext()

        // Setup textures
        backgroundLayer.createTexture()

        // Setup vertex buffers
        val vbos = IntArray(3)
        val vaos = IntArray(3)
        GLES30.glGenBuffers(3, vbos, 0)
        GLES30.glGenVertexArrays(3, vaos, 0)
        screensVbo = vbos[0]
        screensVao = vaos[0]
        isScreensVboAllocated = false

        backgroundLayer.setBuffers(vbos[1], vaos[1])

        screenShadowLayer.setBuffers(vbos[2], vaos[2])

        // Create background, shadow and Lua overlay shaders
        backgroundLayer.createShader()
        screenShadowLayer.createShader()
        overlayShader = ShaderFactory.createShaderProgram(ScreenShaders.OverlayShader)
        areShadersCreated = true

        mustRebuildScreenFilter = true
        synchronized(configurationLock) {
            mustUpdateConfiguration = true
        }

        // The new texture and buffer are empty, so the background has to be loaded into them again
        backgroundLayer.onGlObjectsCreated()
    }

    private fun deleteGlObjects() {
        backgroundLayer.deleteTexture()
        if (screensVbo != 0) {
            GLES30.glDeleteBuffers(3, intArrayOf(screensVbo, backgroundLayer.backgroundVbo, screenShadowLayer.shadowsVbo), 0)
            GLES30.glDeleteVertexArrays(3, intArrayOf(screensVao, backgroundLayer.backgroundVao, screenShadowLayer.shadowsVao), 0)
            screensVbo = 0
            screensVao = 0
            backgroundLayer.setBuffers(0, 0)
            screenShadowLayer.setBuffers(0, 0)
        }
        if (areShadersCreated) {
            backgroundLayer.deleteShader()
            screenShadowLayer.deleteShader()
            overlayShader.delete()
            areShadersCreated = false
        }
        // Rebuilt on the next frame, since mustRebuildScreenFilter is set whenever the GL objects are created again
        screenFilter?.delete()
        screenFilter = null
        frontTimer.free()
    }

    override fun release() {
        deleteGlObjects()
    }

    override fun forgetGpuMemory() {
        backgroundLayer.forgetGpuMemory()
        screenFilter?.forgetGpuMemory()
    }

    private fun applyRendererConfiguration() {
        updateScreenCoordinates(isWindowOnly = false)
        updateShader()
    }

    /** Builds the screen and Lua quads into screensVbo; with [isWindowOnly] it only rebuilds shadows if a drawn rect changed. */
    private fun updateScreenCoordinates(isWindowOnly: Boolean) {
        // The quad vertex index diagram is in docs/code-notes.md.

        // The texture has a 2-row gap (SCREEN_GAP) and a taller top half by the camera margin; the Lua overlay keeps the old layout
        val layout = frameLayout
        val overlayLayout = FrameTextureLayout.OVERLAY

        // Lay out both screens for the current frame width, swap and wide-layout flags (see getScreensDrawing)
        val drawing = if (layout.isOneScreen) {
            // The layout's top screen, which swapping hands to the bottom screen's slot
            getOneScreenDrawing(
                if (areScreensSwapped) bottomScreenRect else topScreenRect, frameTopScreenWidth, layout.oneScreenHeight, layout.topScreenMargin, frameWideWindow,
            )
        } else {
            getScreensDrawing(
                topScreenRect, bottomScreenRect, frameTopScreenWidth, isWideLayout, areScreensSwapped, width, frameWideWindow, layout.topScreenMargin,
                frameTopScreenGuard,
            )
        }
        isBottomScreenWideInQuads = areScreensSwapped && !layout.isOneScreen
        val topScreen = drawing.topScreen
        val bottomScreen = drawing.bottomScreen
        // A one-screen frame takes the opacity of the layout's top screen
        val drawnTopAlpha = if (layout.isOneScreen && areScreensSwapped) bottomAlpha else topAlpha
        // Each screen's middle columns show at nativeRect's size (its 1x size with the camera), so zoom and pan never change it
        val outputScaleNeed = maxOf(topScreen?.let { getOutputScaleNeed(it.nativeRectAt1x) } ?: 0, bottomScreen?.let { getOutputScaleNeed(it.nativeRectAt1x) } ?: 0)
        bottomDraw.pixels = bottomScreen?.let { visibleArea(it.drawRect) } ?: 0L
        screensDrawnPixels = (topScreen?.let { visibleArea(it.drawRect) } ?: 0L) + bottomDraw.pixels
        if (outputScaleNeed != screensOutputScaleNeed) {
            DebugLog.info(LogTags.DEBUG, "OUTCAP: surface ${width.toInt()}x${height.toInt()} need $outputScaleNeed (was $screensOutputScaleNeed): " +
                "top ${topScreen?.let { "${it.nativeRect.width}x${it.nativeRect.height} draw ${it.drawRect.width}x${it.drawRect.height}" } ?: "none"}, " +
                "bottom ${bottomScreen?.let { "${it.nativeRect.width}x${it.nativeRect.height} draw ${it.drawRect.width}x${it.drawRect.height}" } ?: "none"}, " +
                "drawn $screensDrawnPixels px, frame width $frameTopScreenWidth guard $frameTopScreenGuard")
            screensOutputScaleNeed = outputScaleNeed
        }

        // Under-screen first, then the one drawn over it, each screen's Lua drawings after both in the same order
        val topFirst = bottomOnTop
        screenQuadScreens = when {
            topScreen != null && bottomScreen != null -> if (topFirst) SCREENS_TOP_THEN_BOTTOM else SCREENS_BOTTOM_THEN_TOP
            topScreen != null -> SCREENS_TOP
            bottomScreen != null -> SCREENS_BOTTOM
            else -> SCREENS_NONE
        }
        screensShownMask = (if (topScreen != null) OVERLAY_SCREEN_TOP else 0) or (if (bottomScreen != null) OVERLAY_SCREEN_BOTTOM else 0)

        val vertexBuffer = screenVertexBuffer
        vertexBuffer.clear()
        screenQuadScreens.forEach {
            if (it == OVERLAY_SCREEN_TOP) {
                val topV = layout.topScreenV(topScreen!!.topRow)
                val bottomV = layout.topScreenV(topScreen.bottomRow)
                putQuad(vertexBuffer, topScreen.drawRect, topScreen.leftU, topScreen.rightU, topV, bottomV, drawnTopAlpha)
            } else {
                val topV = layout.bottomScreenV(bottomScreen!!.topRow)
                val bottomV = layout.bottomScreenV(bottomScreen.bottomRow)
                putQuad(vertexBuffer, bottomScreen.drawRect, bottomScreen.leftU, bottomScreen.rightU, topV, bottomV, bottomAlpha)
            }
        }
        screenQuadScreens.forEach {
            if (it == OVERLAY_SCREEN_TOP) {
                putOverlayQuad(vertexBuffer, topScreen!!.overlay, 0f, overlayLayout.topScreenBottomV, drawnTopAlpha)
            } else {
                putOverlayQuad(vertexBuffer, bottomScreen!!.overlay, overlayLayout.bottomScreenTopV, 1f, bottomAlpha)
            }
        }
        val usedBytes = vertexBuffer.position() * Float.SIZE_BYTES
        vertexBuffer.position(0)

        GLES30.glBindVertexArray(screensVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, screensVbo)
        // The buffer's storage is made once at its largest size, and only filled after that
        if (!isScreensVboAllocated) {
            GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, MAX_SCREEN_VERTEX_FLOATS * Float.SIZE_BYTES, null, GLES30.GL_DYNAMIC_DRAW)
            isScreensVboAllocated = true
        }
        if (usedBytes > 0) {
            GLES30.glBufferSubData(GLES30.GL_ARRAY_BUFFER, 0, usedBytes, vertexBuffer)
        }
        screenIndices = screenQuadScreens.size * VERTICES_PER_SCREEN

        val topDrawRect = topScreen?.drawRect
        val bottomDrawRect = bottomScreen?.drawRect
        if (!isWindowOnly || !screenShadowLayer.isBuiltFor(topDrawRect, bottomDrawRect)) {
            screenShadowLayer.updateShadowCoordinates(topDrawRect, bottomDrawRect, drawnTopAlpha, bottomAlpha, rendererConfiguration?.screenShadow == true)
        }
    }

    // The part of rect inside the surface, in pixels
    private fun visibleArea(rect: Rect): Long {
        val visibleWidth = minOf(rect.x + rect.width, width.toInt()) - maxOf(rect.x, 0)
        val visibleHeight = minOf(rect.y + rect.height, height.toInt()) - maxOf(rect.y, 0)
        return if (visibleWidth > 0 && visibleHeight > 0) visibleWidth.toLong() * visibleHeight else 0L
    }

    // The output cap's need for a screen whose middle columns are shown at [nativeRect]'s size
    private fun getOutputScaleNeed(nativeRect: Rect): Int {
        return ceil(maxOf(nativeRect.width / SCREEN_WIDTH.toDouble(), nativeRect.height / SCREEN_HEIGHT.toDouble()) - 1e-3).toInt().coerceAtLeast(1)
    }

    /** Writes a screen quad at [rect] showing texture columns [leftU] to [rightU] and rows [topV] to [bottomV]. */
    private fun putQuad(buffer: FloatBuffer, rect: Rect, leftU: Float, rightU: Float, topV: Float, bottomV: Float, alpha: Float) {
        putQuad(buffer, rect.x.toFloat(), rect.y.toFloat(), rect.right.toFloat(), rect.bottom.toFloat(), leftU, rightU, topV, bottomV, alpha)
    }

    /** A screen's Lua drawings quad: the overlay's place, columns and rows ([topV] to [bottomV]). */
    private fun putOverlayQuad(buffer: FloatBuffer, overlay: OverlayDrawing, topV: Float, bottomV: Float, alpha: Float) {
        val rowsTopV = lerpV(topV, bottomV, overlay.topV)
        val rowsBottomV = lerpV(topV, bottomV, overlay.bottomV)
        putQuad(buffer, overlay.left, overlay.top, overlay.right, overlay.bottom, overlay.leftU, overlay.rightU, rowsTopV, rowsBottomV, alpha)
    }

    // start to end at t (0 to 1), landing on the ends exactly
    private fun lerpV(start: Float, end: Float, t: Float): Float = when {
        t <= 0f -> start
        t >= 1f -> end
        else -> start + (end - start) * t
    }

    private fun putQuad(
        buffer: FloatBuffer,
        rectLeft: Float,
        rectTop: Float,
        rectRight: Float,
        rectBottom: Float,
        leftU: Float,
        rightU: Float,
        topV: Float,
        bottomV: Float,
        alpha: Float,
    ) {
        val left = (rectLeft / width) * 2f - 1f
        val right = (rectRight / width) * 2f - 1f
        val top = 1f - rectTop / height * 2f
        val bottom = 1f - rectBottom / height * 2f

        // Position, UVs and alpha, in the vertex order of the indices above
        buffer.put(left).put(bottom).put(leftU).put(bottomV).put(alpha)
        buffer.put(left).put(top).put(leftU).put(topV).put(alpha)
        buffer.put(right).put(top).put(rightU).put(topV).put(alpha)
        buffer.put(left).put(bottom).put(leftU).put(bottomV).put(alpha)
        buffer.put(right).put(top).put(rightU).put(topV).put(alpha)
        buffer.put(right).put(bottom).put(rightU).put(bottomV).put(alpha)
    }

    private fun updateShader() {
        val filtering = rendererConfiguration?.videoFiltering ?: VideoFiltering.NONE
        val screenColors = rendererConfiguration?.screenColors ?: ScreenColors.NONE
        val deband = rendererConfiguration?.deband ?: false
        // Building the filter compiles its shaders, so it's only done when the filter changes
        if (!mustRebuildScreenFilter && filtering == screenFilterFiltering && screenColors == screenFilterScreenColors && deband == screenFilterDeband) {
            return
        }

        // Delete previous shader
        screenFilter?.delete()

        screenFilter = VideoFilterPipeline(VideoFilterShaderProvider.getFilter(filtering, deband), screenColors, effectPrograms)
        screenFilterFiltering = filtering
        screenFilterScreenColors = screenColors
        screenFilterDeband = deband
        mustRebuildScreenFilter = false
    }

    override fun onSurfaceChanged(width: Int, height: Int) {
        synchronized(configurationLock) {
            this.width = width.toFloat()
            this.height = height.toFloat()
            screenShadowLayer.onSurfaceChanged(width, height)
            mustUpdateConfiguration = true
        }

        backgroundLayer.onSurfaceChanged(width, height)
    }

    override fun drawFrame(presentFrameWrapper: PresentFrameWrapper, mayKeepLastDraw: Boolean): Boolean {
        // Whether the layout, the settings, the surface size or the camera's window changed for this frame
        val hasLayoutChanged = applyFrameShape(presentFrameWrapper)

        // debug.melonade.comp1x: a 1x-composited frame uses the 1x shader when only the no-filter shader would run, else it is expanded
        val currentTiltShift = tiltShift
        val currentBloom = bloom
        val currentDepthOfField = depthOfField
        val currentShade = shade
        val currentSun = sun
        val filter = screenFilter
        val halvesAt1xShader = if (
            presentFrameWrapper.isValidFrame && presentFrameWrapper.halvesAt1x != 0 && currentTiltShift == null && currentBloom == null &&
            currentDepthOfField == null && currentShade == null && currentSun == null && filter?.canDrawHalvesAt1x == true
        ) {
            filter.getHalvesAt1xShader()
        } else {
            null
        }

        // debug.melonade.debandfold: deband in the screen shader once per drawn pixel when allowed, else in the pre-pass
        if (switchesGeneration != DebugSwitches.generation) {
            switchesGeneration = DebugSwitches.generation
            isDebandFoldOn = DebugSwitches.readInt("debandfold", 1) != 0
            isFrontTimeOn = DebugSwitches.readInt("gltimers", 0) != 0
            isSkipRepeatOn = DebugSwitches.readInt("skiprepeat", 1) != 0
            skipScreenMode = DebugSwitches.readInt("skipscreen", 1)
            skipScreenCheck = if (skipScreenMode == 2) SkipScreenCheck() else null
            // A new game restarts the frame sequence and can reuse texture names
            forgetDraw()
        }
        val hasLuaEffect = currentTiltShift != null || currentBloom != null || currentDepthOfField != null || currentShade != null || currentSun != null
        val canSkip = mayKeepLastDraw && !hasLayoutChanged
        if (canSkip && isLastDrawRepeated(presentFrameWrapper, currentTiltShift, currentBloom, currentDepthOfField, currentShade, currentSun)) {
            noteSkip(presentFrameWrapper, isRepeat = true)
            return true
        }
        val areScreensUnchanged = canSkip && areScreensUnchanged(presentFrameWrapper, hasLuaEffect)
        if (areScreensUnchanged && skipScreenMode == 1) {
            noteSkip(presentFrameWrapper, isRepeat = false)
            return true
        }
        bottomDraw.foldsDeband = foldsDeband(presentFrameWrapper, filter)

        val isTiming = isFrontTimeOn && frontTimer.begin(presentFrameWrapper, width.toInt(), height.toInt())
        filter?.passTimer = if (isTiming) frontTimer else null
        // Pre-passes must run before anything is drawn to the surface; also called for invalid frames to clear the cache
        val screenTexture = if (halvesAt1xShader == null && filter != null) {
            renderPrePasses(presentFrameWrapper, filter, currentTiltShift, currentBloom, currentDepthOfField, currentShade, currentSun)
        } else {
            null
        }
        if (isTiming) {
            frontTimer.startScreenDraw()
        }

        GLES30.glClear(GLES30.GL_COLOR_BUFFER_BIT)
        if (!presentFrameWrapper.isValidFrame) {
            if (isTiming) {
                frontTimer.end()
            }
            forgetDraw()
            return false
        }

        logDebandFold(presentFrameWrapper, filter, screenTexture)

        backgroundLayer.loadBackgroundIfNeeded()
        backgroundLayer.draw()

        screenShadowLayer.draw()

        // The 1x shader reads which texel the frame's sample picks from these (see VideoFilterPipeline.bindHalvesAt1xCoordinates)
        if (halvesAt1xShader != null) {
            filter?.bindHalvesAt1xCoordinates(presentFrameWrapper.textureWidth, presentFrameWrapper.textureHeight)
        }

        drawScreens(presentFrameWrapper, filter, halvesAt1xShader, screenTexture)
        if (isTiming) {
            frontTimer.end()
        }
        skipScreenCheck?.onDraw(width.toInt(), height.toInt(), areScreensUnchanged)
        // A pass that couldn't draw is tried again on the next present, so a frame drawn without it isn't one to repeat, even while paused
        if (screenTexture?.isComplete == false) {
            forgetDraw()
        } else {
            drawnFrameSequence = presentFrameWrapper.frameSequence
            drawnTextureId = presentFrameWrapper.textureId
            drawnTiltShift = currentTiltShift
            drawnBloom = currentBloom
            drawnDepthOfField = currentDepthOfField
            drawnShade = currentShade
            drawnSun = currentSun
            drawnPictures.remember(presentFrameWrapper, screensShownMask, hasLuaEffect)
        }
        return false
    }

    // The next frame is drawn whatever it shows
    private fun forgetDraw() {
        drawnFrameSequence = 0L
        drawnPictures.forget()
    }

    /** Runs [filter]'s pre-passes, or takes the output another surface made from the same inputs in this present. */
    private fun renderPrePasses(
        presentFrameWrapper: PresentFrameWrapper,
        filter: VideoFilterPipeline,
        currentTiltShift: TiltShift?,
        currentBloom: Bloom?,
        currentDepthOfField: DepthOfField?,
        currentShade: Shade?,
        currentSun: Sun?,
    ): FilterOutput {
        // An invalid frame runs the pipeline, which clears its caches
        val shared = if (presentFrameWrapper.isValidFrame) sharedPrePassOutput else null
        if (shared != null) {
            prePassInputs.filtering = screenFilterFiltering
            prePassInputs.screenColors = screenFilterScreenColors
            prePassInputs.deband = screenFilterDeband
            prePassInputs.isBottomScreenWide = isBottomScreenWideInQuads
            prePassInputs.tiltShift = currentTiltShift
            prePassInputs.bloom = currentBloom
            prePassInputs.depthOfField = currentDepthOfField
            prePassInputs.shade = currentShade
            prePassInputs.sun = currentSun
            val sharedOutput = shared.find(prePassInputs, bottomDraw.foldsDeband, screensShownMask)
            if (sharedOutput != null) {
                filter.markFocusStale()
                return sharedOutput
            }
        }
        val output = filter.renderPrePasses(presentFrameWrapper, isBottomScreenWideInQuads, currentTiltShift, currentBloom, currentDepthOfField,
            currentShade, currentSun, bottomDraw.foldsDeband, sharedPrePassOutput?.bottomDraws ?: ownBottomDraws)
        if (shared != null && output.isComplete) {
            shared.offer(prePassInputs, output)
        }
        return output
    }

    /** Takes the presented frame's width, guard, layout and camera window and rebuilds the quads they change; true if anything changed. */
    private fun applyFrameShape(presentFrameWrapper: PresentFrameWrapper): Boolean {
        var hasLayoutChanged = false
        synchronized(configurationLock) {
            // The screens' UVs and the top screen's rect follow the width of the frame being presented
            if (presentFrameWrapper.isValidFrame && presentFrameWrapper.topScreenWidth != frameTopScreenWidth) {
                frameTopScreenWidth = presentFrameWrapper.topScreenWidth
                mustUpdateConfiguration = true
            }
            // And the guard band in it and its rows, which the quads cut off
            if (presentFrameWrapper.isValidFrame && presentFrameWrapper.topScreenGuard != frameTopScreenGuard) {
                frameTopScreenGuard = presentFrameWrapper.topScreenGuard
                mustUpdateConfiguration = true
            }
            if (presentFrameWrapper.isValidFrame) {
                frameShownTopScreenWidth = presentFrameWrapper.shownTopScreenWidth
            }
            // And the rows of its layout, which the camera's margin makes taller and a one-screen frame changes
            if (presentFrameWrapper.isValidFrame && presentFrameWrapper.layout != frameLayout) {
                frameLayout = presentFrameWrapper.layout
                mustUpdateConfiguration = true
            }
            // The camera's window moves every frame, so only the quads (and shadows if a drawn rect changed) are filled again
            var hasWindowMoved = false
            if (presentFrameWrapper.isValidFrame && presentFrameWrapper.wideWindow != frameWideWindow) {
                frameWideWindow = presentFrameWrapper.wideWindow
                hasWindowMoved = true
            }
            if (mustUpdateConfiguration) {
                applyRendererConfiguration()
                mustUpdateConfiguration = false
                hasLayoutChanged = true
            } else if (hasWindowMoved) {
                updateScreenCoordinates(isWindowOnly = true)
                hasLayoutChanged = true
            }
        }
        return hasLayoutChanged
    }

    /** debug.melonade.debandfold: whether the screen shader debands this frame when no Lua effect has passes. */
    private fun foldsDeband(presentFrameWrapper: PresentFrameWrapper, filter: VideoFilterPipeline?): Boolean {
        val frameTexels = presentFrameWrapper.textureWidth.toLong() * presentFrameWrapper.textureHeight
        return presentFrameWrapper.isValidFrame && filter != null &&
            shouldFoldDeband(isDebandFoldOn, filter.canFoldDeband, screensDrawnPixels, frameTexels) && filter.getDebandScreenShader() != null
    }

    private fun logDebandFold(presentFrameWrapper: PresentFrameWrapper, filter: VideoFilterPipeline?, screenTexture: FilterOutput?) {
        val screensToDeband = screenTexture?.screensToDeband ?: 0
        if (screensToDeband == loggedScreensToDeband) {
            return
        }
        loggedScreensToDeband = screensToDeband
        val place = when (screensToDeband) {
            0 -> "pre-pass or none"
            OVERLAY_SCREEN_BOTTOM -> "pre-pass, the bottom screen in the screen shader"
            else -> "screen shader"
        }
        DebugLog.info(LogTags.DEBUG, "DEBANDFOLD: $place (switch ${if (isDebandFoldOn) 1 else 0}, filter ${filter?.canFoldDeband == true}, " +
            "Lua passes ${screenTexture?.hasLuaPasses == true}, drawn $screensDrawnPixels px, bottom ${bottomDraw.pixels}, " +
            "frame ${presentFrameWrapper.textureWidth}x${presentFrameWrapper.textureHeight} texels)")
    }

    /** Draws the screen quads and each screen's Lua drawings with the picked shader, leaving out the halves the frame didn't draw. */
    private fun drawScreens(
        presentFrameWrapper: PresentFrameWrapper,
        filter: VideoFilterPipeline?,
        halvesAt1xShader: Shader?,
        screenTexture: FilterOutput?,
    ) {
        val drawnHalves = presentFrameWrapper.drawnHalves
        val allShownDrawn = (screensShownMask and drawnHalves) == screensShownMask
        (halvesAt1xShader ?: filter?.screenShader)?.let { shader ->
            GLES30.glDisable(GLES30.GL_DEPTH_TEST)
            GLES30.glEnable(GLES30.GL_BLEND)
            GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)

            GLES30.glBindVertexArray(screensVao)
            GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, screensVbo)

            val topTextureId = screenTexture?.textureId ?: presentFrameWrapper.textureId
            val bottomTextureId = screenTexture?.bottomTextureId ?: presentFrameWrapper.textureId
            // A pre-pass with a scale makes the texture bigger than the frame
            val screenTextureWidth = screenTexture?.width ?: presentFrameWrapper.textureWidth
            val screenTextureHeight = screenTexture?.height ?: presentFrameWrapper.textureHeight
            val screensToDeband = screenTexture?.screensToDeband ?: 0
            val debandShader = if (screensToDeband != 0) filter?.getDebandScreenShader() ?: shader else shader
            val overlayScreens = if (presentFrameWrapper.overlayTextureId != 0) presentFrameWrapper.overlayScreens else 0

            if (overlayScreens == 0 && allShownDrawn && topTextureId == bottomTextureId) {
                // One texture is a frame whose screens both have their deband or neither has
                useScreenShader(debandShader, topTextureId, screenTextureWidth, screenTextureHeight, presentFrameWrapper)
                GLES30.glDrawArrays(GLES30.GL_TRIANGLES, 0, screenIndices)
            } else {
                // Each screen then its Lua drawings, so a screen over the other covers its drawings; skip halves the compositor omitted
                screenQuadScreens.forEachIndexed { index, screen ->
                    if (drawnHalves and screen != 0) {
                        val firstVertex = index * VERTICES_PER_SCREEN
                        val screenTextureId = if (screen == OVERLAY_SCREEN_TOP) topTextureId else bottomTextureId
                        val screenShader = if (screensToDeband and screen != 0) debandShader else shader
                        useScreenShader(screenShader, screenTextureId, screenTextureWidth, screenTextureHeight, presentFrameWrapper)
                        GLES30.glDrawArrays(GLES30.GL_TRIANGLES, firstVertex, VERTICES_PER_SCREEN)

                        if (overlayScreens and screen != 0) {
                            useScreenQuadShader(overlayShader, presentFrameWrapper.overlayTextureId)
                            GLES30.glBlendFunc(GLES30.GL_ONE, GLES30.GL_ONE_MINUS_SRC_ALPHA)
                            GLES30.glDrawArrays(GLES30.GL_TRIANGLES, screenIndices + firstVertex, VERTICES_PER_SCREEN)
                            // Everything else is blended with straight alpha
                            GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)
                        }
                    }
                }
            }

            GLES30.glBindVertexArray(0)
            GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, 0)
        }
    }

    // The checks drawFrame() makes before its skip, without the updates it would make on a change
    override fun isUnchangedRepeat(presentFrameWrapper: PresentFrameWrapper): Boolean {
        if (switchesGeneration != DebugSwitches.generation) {
            return false
        }
        val isRepeat = isLastDrawRepeated(presentFrameWrapper, tiltShift, bloom, depthOfField, shade, sun)
        // A new frame with a changed picture, as on most vsyncs in play, returns before the lock
        if (!isRepeat) {
            val hasLuaEffect = tiltShift != null || bloom != null || depthOfField != null || shade != null || sun != null
            if (skipScreenMode != 1 || !areScreensUnchanged(presentFrameWrapper, hasLuaEffect)) {
                return false
            }
        }
        synchronized(configurationLock) {
            if (mustUpdateConfiguration || presentFrameWrapper.topScreenWidth != frameTopScreenWidth ||
                presentFrameWrapper.topScreenGuard != frameTopScreenGuard || presentFrameWrapper.layout != frameLayout ||
                presentFrameWrapper.wideWindow != frameWideWindow) {
                return false
            }
        }
        noteSkip(presentFrameWrapper, isRepeat)
        return true
    }

    /** debug.melonade.skipscreen: whether [frame]'s shown screens have the pictures of the last draw, over the same background. */
    private fun areScreensUnchanged(frame: PresentFrameWrapper, hasLuaEffect: Boolean): Boolean {
        return skipScreenMode != 0 && drawnPictures.areShownBy(frame, screensShownMask, hasLuaEffect) && backgroundLayer.isUnchangedSinceDraw()
    }

    // The surface shows [frame] from now on, so another present of it is a repeat
    private fun noteSkip(frame: PresentFrameWrapper, isRepeat: Boolean) {
        drawnFrameSequence = frame.frameSequence
        drawnTextureId = frame.textureId
        if (isFrontTimeOn) {
            frontTimer.skip(width.toInt(), height.toInt(), isRepeat)
        }
    }

    /** debug.melonade.skiprepeat: whether [frame] with these Lua effects would draw what the last draw did. */
    private fun isLastDrawRepeated(frame: PresentFrameWrapper, tiltShift: TiltShift?, bloom: Bloom?, depthOfField: DepthOfField?, shade: Shade?, sun: Sun?): Boolean {
        if (!isSkipRepeatOn || !frame.isValidFrame || frame.frameSequence == 0L || frame.frameSequence != drawnFrameSequence || frame.textureId != drawnTextureId ||
            tiltShift != drawnTiltShift || bloom != drawnBloom || depthOfField != drawnDepthOfField || shade != drawnShade || sun != drawnSun) {
            return false
        }
        return backgroundLayer.isUnchangedSinceDraw()
    }

    private fun useScreenShader(shader: Shader, textureId: Int, textureWidth: Int, textureHeight: Int, frame: PresentFrameWrapper) {
        useScreenQuadShader(shader, textureId)
        shader.setTextureSize(textureWidth, textureHeight)
        shader.setTopScreenWidth(frame.topScreenWidth)
        shader.setFrameLayout(frame.layout)
        shader.setBottomScreenWide(isBottomScreenWideInQuads)
        shader.setTopScreenGuard(frame.nativeGuard)
        shader.setHalvesAt1x(frame.halvesAt1x, frame.scaleAt1x, frame.halfScaleAt1x)
    }

    // comp1x only works with the no-filter shader and no deband or pass-adding Lua effect, since expanding first costs more than it saves
    override fun canDrawHalvesAt1x(): Boolean {
        return tiltShift == null && bloom == null && depthOfField == null && shade == null && sun == null &&
            screenFilter?.canDrawHalvesAt1x == true
    }

    override fun outputScaleNeed(): Int = screensOutputScaleNeed

    // The deband the screen filter was last built with (updateScreenFilter), so it follows an in-game toggle
    override fun debandsOutput(): Boolean = screenFilterDeband

    override fun shownScreens(): Int = screensShownMask

    /** Uses [shader] to draw the screen quads with [textureId] bound to its tex uniform, filtered the way the shader asks. */
    private fun useScreenQuadShader(shader: Shader, textureId: Int) {
        shader.use()

        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, textureId)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, shader.textureFiltering)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, shader.textureFiltering)

        setScreenVertexAttributes(shader)
    }
}

// The screen vertex format, which the shadows share
internal fun setScreenVertexAttributes(shader: Shader) {
    GLES30.glVertexAttribPointer(shader.attribPos, 2, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 0)
    GLES30.glVertexAttribPointer(shader.attribUv, 2, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 2 * Float.SIZE_BYTES)
    GLES30.glVertexAttribPointer(shader.attribAlpha, 1, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 4 * Float.SIZE_BYTES)
}
