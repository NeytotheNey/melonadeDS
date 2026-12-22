package me.magnum.melonds.common.runtime

import android.graphics.Bitmap
import androidx.core.graphics.createBitmap
import androidx.core.graphics.set
import java.nio.ByteBuffer
import java.nio.ByteOrder

class ScreenshotFrameBufferProvider {

    companion object {
        // The buffer holds the DS screens' 256x384; a one-screen frame's screenshot fills the start of it
        private const val SCREEN_WIDTH = 256
        private const val SCREEN_HEIGHT = 384
    }

    private var screenshotBuffer: ByteBuffer? = null
    // The last screenshot's size, set by the thread that took it before it reads the screenshot
    @Volatile
    private var screenshotWidth = SCREEN_WIDTH
    @Volatile
    private var screenshotHeight = SCREEN_HEIGHT

    fun frameBuffer(): ByteBuffer {
        return ensureBufferIsReady()
    }

    /** Sets the size of the screenshot the buffer holds, kept within the buffer. */
    fun setScreenshotSize(width: Int, height: Int) {
        screenshotWidth = width.coerceIn(1, SCREEN_WIDTH)
        screenshotHeight = height.coerceIn(1, SCREEN_HEIGHT)
    }

    fun getScreenshot(): Bitmap {
        val frameBuffer = ensureBufferIsReady()
        val width = screenshotWidth
        val height = screenshotHeight

        return createBitmap(width, height).apply {
            for (x in 0 until width) {
                for (y in 0 until height) {
                    val pixelPosition = (y * width + x) * 4
                    // getInt() uses the buffer's little endian order, so BGRA becomes ARGB without a manual conversion.
                    val argbPixel = frameBuffer.getInt(pixelPosition)
                    this[x, y] = argbPixel
                }
            }
        }
    }

    fun clearBuffer() {
        screenshotBuffer?.let { buffer ->
            buffer.position(0)
            repeat(buffer.capacity() / 4) {
                buffer.putInt(0xFF000000.toInt())
            }
        }
    }

    private fun ensureBufferIsReady(): ByteBuffer {
        if (screenshotBuffer != null) {
            return screenshotBuffer!!
        }

        screenshotBuffer = ByteBuffer.allocateDirect(SCREEN_WIDTH * SCREEN_HEIGHT * 4).order(ByteOrder.nativeOrder())
        return screenshotBuffer!!
    }
}
