package me.magnum.melonds.ui.emulator

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.opengl.EGL14
import android.opengl.EGLContext
import android.opengl.GLES30
import android.opengl.GLUtils
import me.magnum.melonds.common.opengl.KotlinGpuMemory
import me.magnum.melonds.common.opengl.Shader
import me.magnum.melonds.common.opengl.ScreenColors
import me.magnum.melonds.common.opengl.ShaderFactory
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
import me.magnum.melonds.domain.model.layout.BackgroundMode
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
import me.magnum.melonds.impl.diagnostics.SvgTimingLog
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration
import me.magnum.melonds.ui.emulator.render.EmulatorRenderer
import me.magnum.melonds.utils.BackgroundDecoder
import me.magnum.melonds.utils.BitmapUtils
import me.magnum.melonds.utils.SvgBackground
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.ceil
import java.util.Locale
import java.nio.FloatBuffer
import kotlin.math.roundToInt

// Screen shadow: radius as a share of the screen's shorter side with a minimum in surface pixels, and alpha at the screen's edge
private const val SHADOW_RADIUS_FACTOR = 0.06f
private const val SHADOW_MIN_RADIUS = 8
private const val SHADOW_STRENGTH = 0.6f

// Screen and shadow vertices: position (2), UVs or distance outside the screen (2) and alpha (1); background vertices have no alpha
private const val FLOATS_PER_VERTEX = 5
private const val BACKGROUND_FLOATS_PER_VERTEX = 4
private const val VERTICES_PER_SCREEN = 6
// Both screens and their Lua drawings
private const val MAX_SCREEN_VERTEX_FLOATS = 4 * VERTICES_PER_SCREEN * FLOATS_PER_VERTEX

// The screens' draw orders (DSRenderer.screenQuadScreens), shared so that picking one allocates nothing
private val SCREENS_NONE = IntArray(0)
private val SCREENS_TOP = intArrayOf(OVERLAY_SCREEN_TOP)
private val SCREENS_BOTTOM = intArrayOf(OVERLAY_SCREEN_BOTTOM)
private val SCREENS_TOP_THEN_BOTTOM = intArrayOf(OVERLAY_SCREEN_TOP, OVERLAY_SCREEN_BOTTOM)
private val SCREENS_BOTTOM_THEN_TOP = intArrayOf(OVERLAY_SCREEN_BOTTOM, OVERLAY_SCREEN_TOP)

class DSRenderer(private val context: Context) : EmulatorRenderer {

    private val configurationLock = Any()
    private var rendererConfiguration: RuntimeRendererConfiguration? = null
    private var mustUpdateConfiguration = false
    private var isBackgroundPositionDirty = false
    private var isBackgroundLoaded = false

    private var backgroundTexture = 0
    // Counted in the performance overlay's GPU memory, which only sees native allocations on its own; GL thread only
    private var backgroundTextureBytes = 0L
    private val backgroundGpuMemory = KotlinGpuMemory()

    private var screenFilter: VideoFilterPipeline? = null
    // Settings the screen filter was built with, so it's only rebuilt when they change; GL thread only
    private var screenFilterFiltering: VideoFiltering? = null
    private var screenFilterScreenColors = ScreenColors.NONE
    private var screenFilterDeband = false
    private var mustRebuildScreenFilter = true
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
    private lateinit var backgroundShader: Shader
    private lateinit var shadowShader: Shader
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
    // debug.melonade.debandfold (default 1) read per game, and whether the last frame folded deband in; GL thread only
    private var isDebandFoldOn = false
    // debug.melonade.gltimers (any non-zero value): the FRONTTIME line, see FrontTimer; GL thread only
    private var isFrontTimeOn = false
    private val frontTimer = FrontTimer()
    private var switchesGeneration = -1
    private var wasDebandFolded = false
    // debug.melonade.skiprepeat (default 1) read per game; drawnFrameSequence is what the last draw showed, 0 for nothing; GL thread only
    private var isSkipRepeatOn = false
    private var drawnFrameSequence = 0L
    private var drawnTextureId = 0
    private var drawnTiltShift: TiltShift? = null
    private var drawnBloom: Bloom? = null
    private var drawnDepthOfField: DepthOfField? = null
    private var drawnShade: Shade? = null
    private var drawnSun: Sun? = null
    private var screenQuadScreens = SCREENS_NONE
    // OVERLAY_SCREEN_* bitmask of screens currently shown by this renderer; GL thread only
    private var screensShownMask = OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM
    // Reused for every quad rebuild, which happens every frame while the camera's window moves; GL thread only
    private val screenVertexBuffer: FloatBuffer = ByteBuffer.allocateDirect(MAX_SCREEN_VERTEX_FLOATS * Float.SIZE_BYTES)
        .order(ByteOrder.nativeOrder())
        .asFloatBuffer()
    // Whether screensVbo has its storage yet (it's made again with the GL objects)
    private var isScreensVboAllocated = false
    // The drawn rects the shadows were last built for, so a camera move that keeps them skips the shadows
    private var shadowTopRect: Rect? = null
    private var shadowBottomRect: Rect? = null
    // Top-screen width of the frame the quads were built for; GL thread only
    private var frameTopScreenWidth = SCREEN_WIDTH
    // The sun shadows' guard band of that frame (PresentFrameWrapper.topScreenGuard), which the quads leave out; GL thread only
    private var frameTopScreenGuard = FrameGuard.NONE
    // The top screen's width as shown, without the guard band, for touch placement; GL thread writes, touch reads
    @Volatile
    var frameShownTopScreenWidth = SCREEN_WIDTH
        private set
    // The frame rows the quads were built for, taller by the camera's margin; GL thread only
    private var frameLayout = FrameTextureLayout(0)
    // The WideMelon camera's window the quads were built for, null without one; GL thread writes, touch input reads
    @Volatile
    var frameWideWindow: WideWindow? = null
        private set

    private var shadowsVbo = 0
    private var shadowsVao = 0
    private var shadowIndices = 0

    private var backgroundVbo = 0
    private var backgroundVao = 0

    // Lock used when manipulating background properties
    private val backgroundLock = Any()
    private var background: RuntimeBackground? = null
    private var mustLoadBackground = false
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

    private var backgroundWidth = 0
    private var backgroundHeight = 0

    // The parsed SVG background and its URI, kept to rasterize again on a size change; guarded by backgroundLock
    private var svgBackground: SvgBackground? = null
    private var svgBackgroundUri: Uri? = null
    // Surface size the SVG background was last rasterized for; guarded by backgroundLock
    private var svgRasterizedWidth = 0
    private var svgRasterizedHeight = 0
    // GL_MAX_TEXTURE_SIZE, read on the GL thread the first time an SVG is rasterized
    private var maxTextureSize = 0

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
        synchronized(backgroundLock) {
            // Set again on each activity start, when the texture still holds it
            if (background == this.background && (isBackgroundLoaded || mustLoadBackground)) {
                return
            }
            // The SVG parse is only kept across resizes and context changes of the same background
            val previousBackground = this.background?.background
            if (previousBackground?.id != background.background?.id || previousBackground?.uri != background.background?.uri) {
                clearSvgBackground()
            }
            this.background = background
            mustLoadBackground = true
            isBackgroundPositionDirty = true
            isBackgroundLoaded = false
        }
        redrawListener?.run()
    }

    private fun screenXToViewportX(x: Int): Float {
        return (x / width) * 2f - 1f
    }

    private fun screenYToViewportY(y: Int): Float {
        return 1f - y / height * 2f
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
        val textures = IntArray(1)
        GLES30.glGenTextures(1, textures, 0)
        backgroundTexture = textures[0]

        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, backgroundTexture)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_S, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_T, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_LINEAR)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_LINEAR)

        // Setup vertex buffers
        val vbos = IntArray(3)
        val vaos = IntArray(3)
        GLES30.glGenBuffers(3, vbos, 0)
        GLES30.glGenVertexArrays(3, vaos, 0)
        screensVbo = vbos[0]
        screensVao = vaos[0]
        isScreensVboAllocated = false

        backgroundVbo = vbos[1]
        backgroundVao = vaos[1]

        shadowsVbo = vbos[2]
        shadowsVao = vaos[2]

        // Create background, shadow and Lua overlay shaders
        backgroundShader = ShaderFactory.createShaderProgram(ScreenShaders.BackgroundShader)
        shadowShader = ShaderFactory.createShaderProgram(ScreenShaders.ScreenShadowShader)
        overlayShader = ShaderFactory.createShaderProgram(ScreenShaders.OverlayShader)
        areShadersCreated = true

        mustRebuildScreenFilter = true
        synchronized(configurationLock) {
            mustUpdateConfiguration = true
        }

        // The new texture and buffer are empty, so the background has to be loaded into them again
        synchronized(backgroundLock) {
            isBackgroundLoaded = false
            isBackgroundPositionDirty = true
            mustLoadBackground = background != null
        }
    }

    private fun deleteGlObjects() {
        if (backgroundTexture != 0) {
            GLES30.glDeleteTextures(1, intArrayOf(backgroundTexture), 0)
            backgroundTexture = 0
            backgroundGpuMemory.add(-backgroundTextureBytes)
            backgroundTextureBytes = 0
        }
        if (screensVbo != 0) {
            GLES30.glDeleteBuffers(3, intArrayOf(screensVbo, backgroundVbo, shadowsVbo), 0)
            GLES30.glDeleteVertexArrays(3, intArrayOf(screensVao, backgroundVao, shadowsVao), 0)
            screensVbo = 0
            screensVao = 0
            backgroundVbo = 0
            backgroundVao = 0
            shadowsVbo = 0
            shadowsVao = 0
        }
        if (areShadersCreated) {
            backgroundShader.delete()
            shadowShader.delete()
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
        backgroundGpuMemory.forget()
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
            getOneScreenDrawing(if (areScreensSwapped) bottomScreenRect else topScreenRect, frameTopScreenWidth, layout.oneScreenHeight)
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
        screensDrawnPixels = (topScreen?.let { visibleArea(it.drawRect) } ?: 0L) + (bottomScreen?.let { visibleArea(it.drawRect) } ?: 0L)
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
        if (!isWindowOnly || topDrawRect != shadowTopRect || bottomDrawRect != shadowBottomRect) {
            updateShadowCoordinates(topDrawRect, bottomDrawRect, drawnTopAlpha)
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

    /** [drawnTopScreenRect] and [drawnBottomScreenRect]: where each screen is drawn, wider than its rect in widescreen. */
    private fun updateShadowCoordinates(drawnTopScreenRect: Rect?, drawnBottomScreenRect: Rect?, drawnTopAlpha: Float) {
        shadowTopRect = drawnTopScreenRect
        shadowBottomRect = drawnBottomScreenRect
        // Empty when the setting is off, so nothing is drawn
        val shadowVertexData = if (rendererConfiguration?.screenShadow == true) {
            listOfNotNull(
                drawnTopScreenRect?.let { buildShadowVertexData(it, drawnTopAlpha) },
                drawnBottomScreenRect?.let { buildShadowVertexData(it, bottomAlpha) },
            )
        } else {
            emptyList()
        }

        val vertexBufferSize = shadowVertexData.sumOf { it.size } * Float.SIZE_BYTES
        val vertexBuffer = ByteBuffer.allocateDirect(vertexBufferSize)
            .order(ByteOrder.nativeOrder())
            .asFloatBuffer()
            .apply {
                shadowVertexData.forEach { put(it) }
                position(0)
            }

        GLES30.glBindVertexArray(shadowsVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, shadowsVbo)
        GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, vertexBufferSize, vertexBuffer, GLES30.GL_STATIC_DRAW)
        shadowIndices = vertexBuffer.capacity() / FLOATS_PER_VERTEX
    }

    private fun buildShadowVertexData(rect: Rect, alpha: Float): FloatArray {
        val radius = (minOf(rect.width, rect.height) * SHADOW_RADIUS_FACTOR).roundToInt().coerceAtLeast(SHADOW_MIN_RADIUS)
        val shadowAlpha = alpha * SHADOW_STRENGTH

        // 3x3 grid of cells around the screen minus the center; each vertex carries its distance outside the screen in radii
        val xs = intArrayOf(rect.x - radius, rect.x, rect.x + rect.width, rect.x + rect.width + radius)
        val ys = intArrayOf(rect.y - radius, rect.y, rect.y + rect.height, rect.y + rect.height + radius)
        val distances = floatArrayOf(1f, 0f, 0f, 1f)

        val vertexData = FloatArray(8 * 6 * FLOATS_PER_VERTEX) // 8 cells, 6 vertices each
        var offset = 0
        for (row in 0 until 3) {
            for (column in 0 until 3) {
                if (row == 1 && column == 1) {
                    continue
                }

                val left = screenXToViewportX(xs[column])
                val right = screenXToViewportX(xs[column + 1])
                val top = screenYToViewportY(ys[row])
                val bottom = screenYToViewportY(ys[row + 1])
                val leftDistance = distances[column]
                val rightDistance = distances[column + 1]
                val topDistance = distances[row]
                val bottomDistance = distances[row + 1]

                // Same vertex order as the screens
                floatArrayOf(
                    // Position    Distance outside                Alpha
                    left, bottom,  leftDistance, bottomDistance,   shadowAlpha,
                    left, top,     leftDistance, topDistance,      shadowAlpha,
                    right, top,    rightDistance, topDistance,     shadowAlpha,
                    left, bottom,  leftDistance, bottomDistance,   shadowAlpha,
                    right, top,    rightDistance, topDistance,     shadowAlpha,
                    right, bottom, rightDistance, bottomDistance,  shadowAlpha,
                ).copyInto(vertexData, offset)
                offset += 6 * FLOATS_PER_VERTEX
            }
        }
        return vertexData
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

        screenFilter = VideoFilterPipeline(VideoFilterShaderProvider.getFilter(filtering, deband), screenColors)
        screenFilterFiltering = filtering
        screenFilterScreenColors = screenColors
        screenFilterDeband = deband
        mustRebuildScreenFilter = false
    }

    override fun onSurfaceChanged(width: Int, height: Int) {
        synchronized(configurationLock) {
            this.width = width.toFloat()
            this.height = height.toFloat()
            mustUpdateConfiguration = true
        }

        synchronized(backgroundLock) {
            isBackgroundPositionDirty = true
            // An SVG background is rasterized again at the new surface size from the kept parse; rasters are only placed again
            val currentUri = background?.background?.uri
            if (svgBackground != null && currentUri != null && currentUri == svgBackgroundUri && (width != svgRasterizedWidth || height != svgRasterizedHeight)) {
                mustLoadBackground = true
            }
        }
    }

    override fun drawFrame(presentFrameWrapper: PresentFrameWrapper, mayKeepLastDraw: Boolean): Boolean {
        // Whether the layout, the settings, the surface size or the camera's window changed for this frame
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
            // A new game restarts the frame sequence and can reuse texture names
            drawnFrameSequence = 0L
        }
        if (isSkipRepeatOn && mayKeepLastDraw && !hasLayoutChanged &&
            isLastDrawRepeated(presentFrameWrapper, currentTiltShift, currentBloom, currentDepthOfField, currentShade, currentSun)) {
            if (isFrontTimeOn) {
                frontTimer.skip(width.toInt(), height.toInt())
            }
            return true
        }
        val frameTexels = presentFrameWrapper.textureWidth.toLong() * presentFrameWrapper.textureHeight
        // Only a Lua effect that adds passes keeps deband in the pre-pass
        val isLuaEffectActive = currentTiltShift?.let { it.hasBlur || it.hasColorBoost } == true || currentBloom?.isOff == false ||
            currentDepthOfField?.isOff == false || currentShade?.isOff == false || currentSun?.isOff == false
        val debandScreenShader = if (
            presentFrameWrapper.isValidFrame && halvesAt1xShader == null && filter != null &&
            shouldFoldDeband(isDebandFoldOn, filter.canFoldDeband, isLuaEffectActive, screensDrawnPixels, frameTexels)
        ) {
            filter.getDebandScreenShader()
        } else {
            null
        }
        if (presentFrameWrapper.isValidFrame && (debandScreenShader != null) != wasDebandFolded) {
            wasDebandFolded = debandScreenShader != null
            DebugLog.info(LogTags.DEBUG, "DEBANDFOLD: ${if (wasDebandFolded) "screen shader" else "pre-pass or none"} (switch ${if (isDebandFoldOn) 1 else 0}, " +
                "filter ${filter?.canFoldDeband == true}, Lua effect $isLuaEffectActive, drawn $screensDrawnPixels px, frame $frameTexels texels)")
        }

        val isTiming = isFrontTimeOn && frontTimer.begin(presentFrameWrapper, width.toInt(), height.toInt())
        // Pre-passes must run before anything is drawn to the surface; also called for invalid frames to clear the cache
        val screenTexture = if (halvesAt1xShader == null) {
            filter?.renderPrePasses(presentFrameWrapper, isBottomScreenWideInQuads, currentTiltShift, currentBloom, currentDepthOfField,
                currentShade, currentSun, foldDeband = debandScreenShader != null)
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
            drawnFrameSequence = 0L
            return false
        }

        loadBackgroundIfNeeded()
        synchronized(backgroundLock) {
            renderBackground()
        }

        if (shadowIndices > 0) {
            renderScreenShadows()
        }

        // The 1x shader reads which texel the frame's sample picks from these (see VideoFilterPipeline.bindHalvesAt1xCoordinates)
        if (halvesAt1xShader != null) {
            filter?.bindHalvesAt1xCoordinates(presentFrameWrapper.textureWidth, presentFrameWrapper.textureHeight)
        }

        val drawnHalves = presentFrameWrapper.drawnHalves
        val allShownDrawn = (screensShownMask and drawnHalves) == screensShownMask
        (halvesAt1xShader ?: debandScreenShader ?: filter?.screenShader)?.let { shader ->
            GLES30.glDisable(GLES30.GL_DEPTH_TEST)
            GLES30.glEnable(GLES30.GL_BLEND)
            GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)

            GLES30.glBindVertexArray(screensVao)
            GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, screensVbo)

            val screenTextureId = screenTexture?.textureId ?: presentFrameWrapper.textureId
            // A pre-pass with a scale makes the texture bigger than the frame
            val screenTextureWidth = screenTexture?.width ?: presentFrameWrapper.textureWidth
            val screenTextureHeight = screenTexture?.height ?: presentFrameWrapper.textureHeight
            val overlayScreens = if (presentFrameWrapper.overlayTextureId != 0) presentFrameWrapper.overlayScreens else 0

            if (overlayScreens == 0 && allShownDrawn) {
                useScreenShader(shader, screenTextureId, screenTextureWidth, screenTextureHeight, presentFrameWrapper)
                GLES30.glDrawArrays(GLES30.GL_TRIANGLES, 0, screenIndices)
            } else {
                // Each screen then its Lua drawings, so a screen over the other covers its drawings; skip halves the compositor omitted
                screenQuadScreens.forEachIndexed { index, screen ->
                    if (drawnHalves and screen != 0) {
                        val firstVertex = index * VERTICES_PER_SCREEN
                        useScreenShader(shader, screenTextureId, screenTextureWidth, screenTextureHeight, presentFrameWrapper)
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
        if (isTiming) {
            frontTimer.end()
        }
        // A pass that couldn't draw is tried again on the next present, so a frame drawn without it isn't one to repeat
        if (isSkipRepeatOn && screenTexture?.isComplete == false) {
            drawnFrameSequence = 0L
        } else if (isSkipRepeatOn) {
            drawnFrameSequence = presentFrameWrapper.frameSequence
            drawnTextureId = presentFrameWrapper.textureId
            drawnTiltShift = currentTiltShift
            drawnBloom = currentBloom
            drawnDepthOfField = currentDepthOfField
            drawnShade = currentShade
            drawnSun = currentSun
        }
        return false
    }

    // The checks drawFrame() makes before its skip, without the updates it would make on a change
    override fun isUnchangedRepeat(presentFrameWrapper: PresentFrameWrapper): Boolean {
        // A new frame, as on most vsyncs in play, returns before the lock
        if (!isSkipRepeatOn || switchesGeneration != DebugSwitches.generation || !presentFrameWrapper.isValidFrame ||
            presentFrameWrapper.frameSequence != drawnFrameSequence) {
            return false
        }
        synchronized(configurationLock) {
            if (mustUpdateConfiguration || presentFrameWrapper.topScreenWidth != frameTopScreenWidth ||
                presentFrameWrapper.topScreenGuard != frameTopScreenGuard || presentFrameWrapper.layout != frameLayout ||
                presentFrameWrapper.wideWindow != frameWideWindow) {
                return false
            }
        }
        if (!isLastDrawRepeated(presentFrameWrapper, tiltShift, bloom, depthOfField, shade, sun)) {
            return false
        }
        if (isFrontTimeOn) {
            frontTimer.skip(width.toInt(), height.toInt())
        }
        return true
    }

    /** debug.melonade.skiprepeat: whether [frame] with these Lua effects would draw what the last draw did. */
    private fun isLastDrawRepeated(frame: PresentFrameWrapper, tiltShift: TiltShift?, bloom: Bloom?, depthOfField: DepthOfField?, shade: Shade?, sun: Sun?): Boolean {
        if (!frame.isValidFrame || frame.frameSequence == 0L || frame.frameSequence != drawnFrameSequence || frame.textureId != drawnTextureId ||
            tiltShift != drawnTiltShift || bloom != drawnBloom || depthOfField != drawnDepthOfField || shade != drawnShade || sun != drawnSun) {
            return false
        }
        synchronized(backgroundLock) {
            return !mustLoadBackground && !(isBackgroundLoaded && isBackgroundPositionDirty)
        }
    }

    private fun useScreenShader(shader: Shader, textureId: Int, textureWidth: Int, textureHeight: Int, frame: PresentFrameWrapper) {
        useScreenQuadShader(shader, textureId)
        shader.setTextureSize(textureWidth, textureHeight)
        shader.setTopScreenWidth(frame.topScreenWidth)
        shader.setFrameLayout(frame.layout)
        shader.setBottomScreenWide(isBottomScreenWideInQuads)
        shader.setTopScreenGuard(frame.topScreenGuard)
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
        GLES30.glUniform1i(shader.uniformTex, 0)
    }

    private fun setScreenVertexAttributes(shader: Shader) {
        GLES30.glVertexAttribPointer(shader.attribPos, 2, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 0)
        GLES30.glVertexAttribPointer(shader.attribUv, 2, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 2 * Float.SIZE_BYTES)
        GLES30.glVertexAttribPointer(shader.attribAlpha, 1, GLES30.GL_FLOAT, false, FLOATS_PER_VERTEX * Float.SIZE_BYTES, 4 * Float.SIZE_BYTES)
    }

    private fun renderBackground() {
        if (!isBackgroundLoaded) {
            return
        }

        if (isBackgroundPositionDirty) {
            updateBackgroundPosition()
        }

        GLES30.glBindVertexArray(backgroundVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, backgroundVbo)

        backgroundShader.use()

        GLES30.glActiveTexture(GLES30.GL_TEXTURE0)
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, backgroundTexture)

        GLES30.glVertexAttribPointer(backgroundShader.attribPos, 2, GLES30.GL_FLOAT, false, BACKGROUND_FLOATS_PER_VERTEX * Float.SIZE_BYTES, 0)
        GLES30.glVertexAttribPointer(backgroundShader.attribUv, 2, GLES30.GL_FLOAT, false, BACKGROUND_FLOATS_PER_VERTEX * Float.SIZE_BYTES, 2 * Float.SIZE_BYTES)
        GLES30.glUniform1i(backgroundShader.uniformTex, 0)

        GLES30.glDrawArrays(GLES30.GL_TRIANGLES, 0, 6)
    }

    private fun renderScreenShadows() {
        GLES30.glDisable(GLES30.GL_DEPTH_TEST)
        GLES30.glEnable(GLES30.GL_BLEND)
        GLES30.glBlendFunc(GLES30.GL_SRC_ALPHA, GLES30.GL_ONE_MINUS_SRC_ALPHA)

        GLES30.glBindVertexArray(shadowsVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, shadowsVbo)

        shadowShader.use()
        setScreenVertexAttributes(shadowShader)

        GLES30.glDrawArrays(GLES30.GL_TRIANGLES, 0, shadowIndices)
    }

    /** Loads the background into its texture if needed; GL thread only, decoding outside backgroundLock and dropping stale results. */
    private fun loadBackgroundIfNeeded() {
        val request = synchronized(backgroundLock) {
            if (!mustLoadBackground) {
                return
            }
            mustLoadBackground = false

            val currentBackground = background ?: return
            val uri = currentBackground.background?.uri
            if (uri == null) {
                clearSvgBackground()
                return
            }
            val cachedSvg = svgBackground?.takeIf { svgBackgroundUri == uri }
            if (cachedSvg != null) {
                BackgroundLoadRequest(currentBackground, uri, cachedSvg, svgRasterizedWidth, svgRasterizedHeight)
            } else {
                BackgroundLoadRequest(currentBackground, uri, null, 0, 0)
            }
        }

        val surfaceWidth = width.roundToInt()
        val surfaceHeight = height.roundToInt()
        val isSvgStartNanos = System.nanoTime()
        val isSvg = request.cachedSvg != null || BackgroundDecoder.isSvg(context, request.uri)
        val isSvgEndNanos = System.nanoTime()
        val svg = if (isSvg) request.cachedSvg ?: BackgroundDecoder.parseSvg(context, request.uri) else null
        val parseEndNanos = System.nanoTime()
        val bitmap = when {
            svg != null -> svg.rasterize(surfaceWidth, surfaceHeight, request.background.mode, getMaxTextureSize())
            // An SVG that can't be parsed is left out, same as a raster background that fails to decode
            isSvg -> null
            else -> decodeRasterBackground(request.uri)
        }
        val rasterEndNanos = System.nanoTime()
        var uploadNanos = 0L

        synchronized(backgroundLock) {
            // setBackground() was called while this was loading, so the next frame loads the new one
            if (mustLoadBackground || background !== request.background) {
                bitmap?.recycle()
                return
            }

            if (svg != null) {
                svgBackground = svg
                svgBackgroundUri = request.uri
                svgRasterizedWidth = surfaceWidth
                svgRasterizedHeight = surfaceHeight
            } else {
                clearSvgBackground()
            }

            bitmap?.let {
                val uploadStartNanos = System.nanoTime()
                uploadBackgroundBitmap(it)
                uploadNanos = System.nanoTime() - uploadStartNanos
            }
        }

        if (svg != null && bitmap != null) {
            SvgTimingLog.log(
                source = SvgTimingLog.SOURCE_RENDERER,
                backgroundName = request.background.background?.name,
                lastWidth = request.rasterizedWidth,
                lastHeight = request.rasterizedHeight,
                width = surfaceWidth,
                height = surfaceHeight,
                isSvgNanos = isSvgEndNanos - isSvgStartNanos,
                parseNanos = if (request.cachedSvg == null) parseEndNanos - isSvgEndNanos else null,
                rasterNanos = rasterEndNanos - parseEndNanos,
                uploadNanos = uploadNanos,
            )
        }
    }

    // The background to load, read under backgroundLock, with its kept SVG parse and the size last rasterized from it, if any
    private class BackgroundLoadRequest(
        val background: RuntimeBackground,
        val uri: Uri,
        val cachedSvg: SvgBackground?,
        val rasterizedWidth: Int,
        val rasterizedHeight: Int,
    )

    // Guarded by backgroundLock
    private fun clearSvgBackground() {
        svgBackground = null
        svgBackgroundUri = null
        svgRasterizedWidth = 0
        svgRasterizedHeight = 0
    }

    private fun getMaxTextureSize(): Int {
        if (maxTextureSize <= 0) {
            val maxSize = IntArray(1)
            GLES30.glGetIntegerv(GLES30.GL_MAX_TEXTURE_SIZE, maxSize, 0)
            maxTextureSize = maxSize[0]
        }
        return maxTextureSize
    }

    private fun decodeRasterBackground(uri: Uri): Bitmap? {
        val backgroundSampleSize = BitmapUtils.calculateMinimumSampleSize(context, uri, width.roundToInt(), height.roundToInt())

        val bitmapResult = runCatching {
            context.contentResolver.openInputStream(uri)?.let { stream ->
                val options = BitmapFactory.Options().apply {
                    inSampleSize = backgroundSampleSize
                }

                BitmapFactory.decodeStream(stream, null, options)
            }
        }

        return bitmapResult.getOrNull()
    }

    /** Replaces the background texture's image with [bitmap], which is recycled; call under backgroundLock. */
    private fun uploadBackgroundBitmap(bitmap: Bitmap) {
        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, backgroundTexture)
        GLUtils.texImage2D(GLES30.GL_TEXTURE_2D, 0, bitmap, 0)
        val textureBytes = bitmap.byteCount.toLong()
        backgroundGpuMemory.add(textureBytes - backgroundTextureBytes)
        backgroundTextureBytes = textureBytes
        backgroundWidth = bitmap.width
        backgroundHeight = bitmap.height
        bitmap.recycle()

        isBackgroundLoaded = true
        isBackgroundPositionDirty = true
    }

    private fun updateBackgroundPosition() {
        val background = background ?: return
        val coords = getBackgroundCoords(background.mode, backgroundWidth, backgroundHeight)

        val vertexData = floatArrayOf(
            // Position             UVs
            coords[0], coords[1],   0f, 1f,
            coords[2], coords[3],   0f, 0f,
            coords[4], coords[5],   1f, 0f,
            coords[6], coords[7],   0f, 1f,
            coords[8], coords[9],   1f, 0f,
            coords[10], coords[11], 1f, 1f,
        )

        val vertexBufferSize = vertexData.size * Float.SIZE_BYTES
        val vertexBuffer = ByteBuffer.allocateDirect(vertexBufferSize)
            .order(ByteOrder.nativeOrder())
            .asFloatBuffer()
            .put(vertexData)
            .position(0)

        GLES30.glBindVertexArray(backgroundVao)
        GLES30.glBindBuffer(GLES30.GL_ARRAY_BUFFER, backgroundVbo)
        GLES30.glBufferData(GLES30.GL_ARRAY_BUFFER, vertexBufferSize, vertexBuffer, GLES30.GL_STATIC_DRAW)

        isBackgroundPositionDirty = false
    }

    private fun getBackgroundCoords(backgroundMode: BackgroundMode, backgroundWidth: Int, backgroundHeight: Int): Array<Float> {
        val backgroundAspectRatio = backgroundWidth / backgroundHeight.toFloat()
        val screenAspectRatio = width / height

        return when (backgroundMode) {
            BackgroundMode.STRETCH -> {
                arrayOf(
                    -1f, -1f,
                    -1f, 1f,
                    1f, 1f,
                    -1f, -1f,
                    1f, 1f,
                    1f, -1f
                )
            }
            BackgroundMode.FIT_CENTER -> {
                if (screenAspectRatio > backgroundAspectRatio) {
                    val scaleFactor = width / backgroundWidth
                    val relativeBackgroundWidth = height / (backgroundHeight * scaleFactor) * 2f
                    arrayOf(
                        -(relativeBackgroundWidth / 2f), -1f,
                        -(relativeBackgroundWidth / 2f), 1f,
                        relativeBackgroundWidth / 2f, 1f,
                        -(relativeBackgroundWidth / 2f), -1f,
                        relativeBackgroundWidth / 2f, 1f,
                        relativeBackgroundWidth / 2f, -1f
                    )
                } else {
                    val scaleFactor = height / backgroundHeight
                    val relativeBackgroundHeight = width / (backgroundWidth * scaleFactor) * 2f
                    arrayOf(
                        -1f, -(relativeBackgroundHeight / 2f),
                        -1f, relativeBackgroundHeight / 2f,
                        1f, relativeBackgroundHeight / 2f,
                        -1f, -(relativeBackgroundHeight / 2f),
                        1f, relativeBackgroundHeight / 2f,
                        1f, -(relativeBackgroundHeight / 2f)
                    )
                }
            }
            BackgroundMode.FIT_LEFT -> {
                if (screenAspectRatio > backgroundAspectRatio) {
                    val scaleFactor = width / backgroundWidth
                    val relativeBackgroundWidth = height / (backgroundHeight * scaleFactor) * 2f
                    arrayOf(
                        -1f, -1f,
                        -1f, 1f,
                        -1 + relativeBackgroundWidth, 1f,
                        -1f, -1f,
                        -1 + relativeBackgroundWidth, 1f,
                        -1 + relativeBackgroundWidth, -1f
                    )
                } else {
                    val scaleFactor = height / backgroundHeight
                    val relativeBackgroundHeight = width / (backgroundWidth * scaleFactor) * 2f
                    arrayOf(
                        -1f, -(relativeBackgroundHeight / 2f),
                        -1f, relativeBackgroundHeight / 2f,
                        1f, relativeBackgroundHeight / 2f,
                        -1f, -(relativeBackgroundHeight / 2f),
                        1f, relativeBackgroundHeight / 2f,
                        1f, -(relativeBackgroundHeight / 2f)
                    )
                }
            }
            BackgroundMode.FIT_RIGHT -> {
                if (screenAspectRatio > backgroundAspectRatio) {
                    val scaleFactor = width / backgroundWidth
                    val relativeBackgroundWidth = height / (backgroundHeight * scaleFactor) * 2f
                    arrayOf(
                        1f - relativeBackgroundWidth, -1f,
                        1f - relativeBackgroundWidth, 1f,
                        1f, 1f,
                        1f - relativeBackgroundWidth, -1f,
                        1f, 1f,
                        1f, -1f
                    )
                } else {
                    val scaleFactor = height / backgroundHeight
                    val relativeBackgroundHeight = width / (backgroundWidth * scaleFactor) * 2f
                    arrayOf(
                        -1f, -(relativeBackgroundHeight / 2f),
                        -1f, relativeBackgroundHeight / 2f,
                        1f, relativeBackgroundHeight / 2f,
                        -1f, -(relativeBackgroundHeight / 2f),
                        1f, relativeBackgroundHeight / 2f,
                        1f, -(relativeBackgroundHeight / 2f)
                    )
                }
            }
            BackgroundMode.FIT_TOP -> {
                if (screenAspectRatio > backgroundAspectRatio) {
                    val scaleFactor = width / backgroundWidth
                    val relativeBackgroundWidth = height / (backgroundHeight * scaleFactor) * 2f
                    arrayOf(
                        -(relativeBackgroundWidth / 2f), -1f,
                        -(relativeBackgroundWidth / 2f), 1f,
                        relativeBackgroundWidth / 2f, 1f,
                        -(relativeBackgroundWidth / 2f), -1f,
                        relativeBackgroundWidth / 2f, 1f,
                        relativeBackgroundWidth / 2f, -1f
                    )
                } else {
                    val scaleFactor = height / backgroundHeight
                    val relativeBackgroundHeight = width / (backgroundWidth * scaleFactor) * 2f
                    arrayOf(
                        -1f, 1f - relativeBackgroundHeight,
                        -1f, 1f,
                        1f, 1f,
                        -1f, 1f - relativeBackgroundHeight,
                        1f, 1f,
                        1f, 1f - relativeBackgroundHeight
                    )
                }
            }
            BackgroundMode.FIT_BOTTOM -> {
                if (screenAspectRatio > backgroundAspectRatio) {
                    val scaleFactor = width / backgroundWidth
                    val relativeBackgroundWidth = height / (backgroundHeight * scaleFactor) * 2f
                    arrayOf(
                        -(relativeBackgroundWidth / 2f), -1f,
                        -(relativeBackgroundWidth / 2f), 1f,
                        relativeBackgroundWidth / 2f, 1f,
                        -(relativeBackgroundWidth / 2f), -1f,
                        relativeBackgroundWidth / 2f, 1f,
                        relativeBackgroundWidth / 2f, -1f
                    )
                } else {
                    val scaleFactor = height / backgroundHeight
                    val relativeBackgroundHeight = width / (backgroundWidth * scaleFactor) * 2f
                    arrayOf(
                        -1f, -1f,
                        -1f, -1f + relativeBackgroundHeight,
                        1f, -1f + relativeBackgroundHeight,
                        -1f, -1f,
                        1f, -1f + relativeBackgroundHeight,
                        1f, -1f
                    )
                }
            }
        }
    }
}

/** debug.melonade.gltimers: GPU time of one surface's pre-passes and draw via timer queries, logged once a second; GL thread only. */
private class FrontTimer {
    // Whether the extension and its counter bits were checked in the current context, and the answer
    private var isChecked = false
    private var isUsable = false
    // The context the queries were made in; they're gone with it
    private var queryContext: EGLContext? = null
    private var hasQueries = false
    // Slot n's pre-pass query is at 2n, its screen draw query at 2n + 1
    private val queries = IntArray(SLOTS * 2)
    private val isPending = BooleanArray(SLOTS)
    // disjointEvents when each slot was started
    private val slotDisjointEvents = IntArray(SLOTS)
    private var slot = 0
    private val value = IntArray(1)
    private var lastFrameSequence = 0L
    private var windowStartNs = 0L
    private var draws = 0
    private var newFrames = 0
    // Repeats not drawn (debug.melonade.skiprepeat), so draws plus skipped is every frame presented to the surface
    private var skipped = 0
    private var samples = 0
    private var busy = 0
    private var disjoint = 0
    private var bad = 0
    private var preSumNs = 0L
    private var preMaxNs = 0L
    private var drawSumNs = 0L
    private var drawMaxNs = 0L

    /** Deletes the queries, or forgets them if their context is gone; called wherever the renderer frees its GL objects. */
    fun free() {
        if (hasQueries && EGL14.eglGetCurrentContext() == queryContext) {
            GLES30.glDeleteQueries(queries.size, queries, 0)
        }
        hasQueries = false
        isPending.fill(false)
        isChecked = false
    }

    /** Collects the slot's last sample, logs once a second and starts timing the pre-passes; false (and nothing done) if it can't time. */
    fun begin(frame: PresentFrameWrapper, surfaceWidth: Int, surfaceHeight: Int): Boolean {
        if (!isChecked) {
            isChecked = true
            isUsable = checkTimerQuery()
        }
        if (!isUsable) {
            return false
        }
        if (!hasQueries) {
            GLES30.glGenQueries(queries.size, queries, 0)
            queryContext = EGL14.eglGetCurrentContext()
            hasQueries = true
        }

        rollWindow(surfaceWidth, surfaceHeight)
        collect()
        draws++
        if (frame.isValidFrame && frame.frameSequence != 0L && frame.frameSequence != lastFrameSequence) {
            newFrames++
            lastFrameSequence = frame.frameSequence
        }
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[2 * slot])
        return true
    }

    /** Counts a repeat the renderer didn't draw (debug.melonade.skiprepeat), and logs once a second as [begin] does. */
    fun skip(surfaceWidth: Int, surfaceHeight: Int) {
        if (!isUsable) {
            return
        }
        rollWindow(surfaceWidth, surfaceHeight)
        skipped++
    }

    // Logs the window's line once a second and starts the next window
    private fun rollWindow(surfaceWidth: Int, surfaceHeight: Int) {
        val now = System.nanoTime()
        val elapsedNs = now - windowStartNs
        val isStale = windowStartNs == 0L || elapsedNs >= 2 * NS_PER_SECOND
        if (!isStale && elapsedNs >= NS_PER_SECOND) {
            DebugLog.info(LogTags.DEBUG, String.format(Locale.US, "FRONTTIME: surface %dx%d draws/s %.1f new/s %.1f samples %d pre_us %d pre_max_us %d " +
                "draw_us %d draw_max_us %d busy %d disjoint %d bad %d skipped/s %.1f", surfaceWidth, surfaceHeight, draws * 1e9 / elapsedNs,
                newFrames * 1e9 / elapsedNs, samples, preSumNs / 1000 / maxOf(samples, 1), preMaxNs / 1000,
                drawSumNs / 1000 / maxOf(samples, 1), drawMaxNs / 1000, busy, disjoint, bad, skipped * 1e9 / elapsedNs))
        }
        // A window over two seconds is stale (the switch was off, a new game, or nothing drew): it and the slots started in it are dropped
        if (isStale) {
            isPending.fill(false)
        }
        if (isStale || elapsedNs >= NS_PER_SECOND) {
            windowStartNs = now
            draws = 0
            newFrames = 0
            skipped = 0
            samples = 0
            busy = 0
            disjoint = 0
            bad = 0
            preSumNs = 0L
            preMaxNs = 0L
            drawSumNs = 0L
            drawMaxNs = 0L
        }
    }

    fun startScreenDraw() {
        GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        GLES30.glBeginQuery(GL_TIME_ELAPSED_EXT, queries[2 * slot + 1])
    }

    fun end() {
        GLES30.glEndQuery(GL_TIME_ELAPSED_EXT)
        isPending[slot] = true
        slot = (slot + 1) % SLOTS
    }

    // The extension, and a timer with bits, so a driver that lists it without a counter logs once and stays off
    private fun checkTimerQuery(): Boolean {
        if (GLES30.glGetString(GLES30.GL_EXTENSIONS)?.contains("GL_EXT_disjoint_timer_query") != true) {
            DebugLog.info(LogTags.DEBUG, "FRONTTIME: unavailable (no GL_EXT_disjoint_timer_query)")
            return false
        }
        GLES30.glGetQueryiv(GL_TIME_ELAPSED_EXT, GL_QUERY_COUNTER_BITS_EXT, value, 0)
        if (value[0] == 0) {
            DebugLog.info(LogTags.DEBUG, "FRONTTIME: unavailable (0 counter bits)")
            return false
        }
        return true
    }

    // Read the slot's last sample in the spec's order: results available, then the disjoint flag
    private fun collect() {
        val wasPending = isPending[slot]
        val isReady = wasPending && isAvailable(queries[2 * slot]) && isAvailable(queries[2 * slot + 1])
        GLES30.glGetIntegerv(GL_GPU_DISJOINT_EXT, value, 0)
        if (value[0] != 0) {
            disjointEvents++
        }
        if (wasPending && !isReady) {
            busy++
        } else if (isReady && disjointEvents != slotDisjointEvents[slot]) {
            disjoint++
        } else if (isReady) {
            val preNs = result(queries[2 * slot])
            val drawNs = result(queries[2 * slot + 1])
            // As the core's GLTIME: a range over a second is a bad read (a negative time read as unsigned), not a real draw
            if (preNs > NS_PER_SECOND || drawNs > NS_PER_SECOND) {
                bad++
            } else {
                samples++
                preSumNs += preNs
                preMaxNs = maxOf(preMaxNs, preNs)
                drawSumNs += drawNs
                drawMaxNs = maxOf(drawMaxNs, drawNs)
            }
        }
        slotDisjointEvents[slot] = disjointEvents
    }

    private fun isAvailable(query: Int): Boolean {
        GLES30.glGetQueryObjectuiv(query, GLES30.GL_QUERY_RESULT_AVAILABLE, value, 0)
        return value[0] != 0
    }

    // GLES30 has only the 32-bit read (no glGetQueryObjectui64vEXT binding), which holds up to 4.29 s, far beyond one draw's range
    private fun result(query: Int): Long {
        GLES30.glGetQueryObjectuiv(query, GLES30.GL_QUERY_RESULT, value, 0)
        return value[0].toLong() and 0xFFFFFFFFL
    }

    private companion object {
        const val SLOTS = 3
        const val NS_PER_SECOND = 1_000_000_000L
        const val GL_QUERY_COUNTER_BITS_EXT = 0x8864
        const val GL_TIME_ELAPSED_EXT = 0x88BF
        const val GL_GPU_DISJOINT_EXT = 0x8FBB
        // Shared by both surfaces' timers, since they draw in one context and reading the disjoint flag clears it; GL thread only
        var disjointEvents = 0
    }
}
