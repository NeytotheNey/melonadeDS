package me.magnum.melonds.utils

import android.graphics.Bitmap
import java.nio.ByteBuffer

object DsScreenshotConverter {

    /** A [width] x [height] screenshot whose rows start at the buffer's start, as the core writes it. */
    fun fromByteBufferToBitmap(buffer: ByteBuffer, width: Int, height: Int): Bitmap {
        return Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).apply {
            // Texture buffer is in BGR format. Convert to RGB
            for (x in 0 until width) {
                for (y in 0 until height) {
                    val b = buffer[(y * width + x) * 4 + 0].toInt() and 0xFF
                    val g = buffer[(y * width + x) * 4 + 1].toInt() and 0xFF
                    val r = buffer[(y * width + x) * 4 + 2].toInt() and 0xFF
                    val argbPixel = 0xFF000000.toInt() or r.shl(16) or g.shl(8) or b
                    setPixel(x, y, argbPixel)
                }
            }
        }
    }
}
