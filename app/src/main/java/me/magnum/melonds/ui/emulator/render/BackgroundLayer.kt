package me.magnum.melonds.ui.emulator.render

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.opengl.GLES30
import android.opengl.GLUtils
import me.magnum.melonds.common.opengl.KotlinGpuMemory
import me.magnum.melonds.common.opengl.Shader
import me.magnum.melonds.common.opengl.ShaderFactory
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.impl.diagnostics.SvgTimingLog
import me.magnum.melonds.utils.BackgroundDecoder
import me.magnum.melonds.utils.BitmapUtils
import me.magnum.melonds.utils.SvgBackground
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt

// Background vertices: position (2) and UVs (2)
private const val BACKGROUND_FLOATS_PER_VERTEX = 4

/** DSRenderer's background picture: its texture, quad, shader and SVG parse, loaded and drawn on the GL thread. */
internal class BackgroundLayer(private val context: Context) {

    private var isBackgroundPositionDirty = false
    private var isBackgroundLoaded = false

    private var backgroundTexture = 0
    // Counted in the performance overlay's GPU memory, which only sees native allocations on its own; GL thread only
    private var backgroundTextureBytes = 0L
    private val backgroundGpuMemory = KotlinGpuMemory()

    private lateinit var backgroundShader: Shader

    // Made by DSRenderer with its other buffers in one call, and deleted the same way
    var backgroundVbo = 0
        private set
    var backgroundVao = 0
        private set

    // Lock used when manipulating background properties
    private val backgroundLock = Any()
    private var background: RuntimeBackground? = null
    private var mustLoadBackground = false

    // The surface size, as DSRenderer.onSurfaceChanged got it; GL thread only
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

    /** Shows [background] from the next frame; false if it's the one already shown or loading. */
    fun setBackground(background: RuntimeBackground): Boolean {
        synchronized(backgroundLock) {
            // Set again on each activity start, when the texture still holds it
            if (background == this.background && (isBackgroundLoaded || mustLoadBackground)) {
                return false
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
        return true
    }

    fun createTexture() {
        val textures = IntArray(1)
        GLES30.glGenTextures(1, textures, 0)
        backgroundTexture = textures[0]

        GLES30.glBindTexture(GLES30.GL_TEXTURE_2D, backgroundTexture)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_S, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_WRAP_T, GLES30.GL_CLAMP_TO_EDGE)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MIN_FILTER, GLES30.GL_LINEAR)
        GLES30.glTexParameteri(GLES30.GL_TEXTURE_2D, GLES30.GL_TEXTURE_MAG_FILTER, GLES30.GL_LINEAR)
    }

    fun setBuffers(vbo: Int, vao: Int) {
        backgroundVbo = vbo
        backgroundVao = vao
    }

    fun createShader() {
        backgroundShader = ShaderFactory.createShaderProgram(ScreenShaders.BackgroundShader)
    }

    /** After DSRenderer made its GL objects again: the new texture and buffer are empty, so the background is loaded into them again. */
    fun onGlObjectsCreated() {
        synchronized(backgroundLock) {
            isBackgroundLoaded = false
            isBackgroundPositionDirty = true
            mustLoadBackground = background != null
        }
    }

    fun deleteTexture() {
        if (backgroundTexture != 0) {
            GLES30.glDeleteTextures(1, intArrayOf(backgroundTexture), 0)
            backgroundTexture = 0
            backgroundGpuMemory.add(-backgroundTextureBytes)
            backgroundTextureBytes = 0
        }
    }

    fun deleteShader() {
        backgroundShader.delete()
    }

    fun forgetGpuMemory() {
        backgroundGpuMemory.forget()
    }

    fun onSurfaceChanged(width: Int, height: Int) {
        this.width = width.toFloat()
        this.height = height.toFloat()
        synchronized(backgroundLock) {
            isBackgroundPositionDirty = true
            // An SVG background is rasterized again at the new surface size from the kept parse; rasters are only placed again
            val currentUri = background?.background?.uri
            if (svgBackground != null && currentUri != null && currentUri == svgBackgroundUri && (width != svgRasterizedWidth || height != svgRasterizedHeight)) {
                mustLoadBackground = true
            }
        }
    }

    /** Whether the next draw shows the background as the last draw did, with nothing to load or place. */
    fun isUnchangedSinceDraw(): Boolean {
        synchronized(backgroundLock) {
            return !mustLoadBackground && !(isBackgroundLoaded && isBackgroundPositionDirty)
        }
    }

    fun draw() {
        synchronized(backgroundLock) {
            renderBackground()
        }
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

    /** Loads the background into its texture if needed; GL thread only, decoding outside backgroundLock and dropping stale results. */
    fun loadBackgroundIfNeeded() {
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
