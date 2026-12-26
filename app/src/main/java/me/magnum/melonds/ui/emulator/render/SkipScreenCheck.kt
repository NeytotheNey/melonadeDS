package me.magnum.melonds.ui.emulator.render

import android.opengl.GLES30
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LogTags
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** debug.melonade.skipscreen 2: compares each draw that 1 would skip with the surface's last draw it wouldn't, logged once a second; GL thread only. */
internal class SkipScreenCheck {
    private var width = 0
    private var height = 0
    // The last draw that 1 would make too, and the one to compare with it
    private var kept: ByteBuffer? = null
    private var read: ByteBuffer? = null
    private var hasKept = false
    private var windowStartNs = 0L
    private var draws = 0
    private var compared = 0
    private var different = 0
    private var maxPixels = 0

    /** After a draw and before its swap; [isSkippable] says whether skipscreen 1 would have skipped it. */
    fun onDraw(surfaceWidth: Int, surfaceHeight: Int, isSkippable: Boolean) {
        if (surfaceWidth <= 0 || surfaceHeight <= 0) {
            return
        }
        if (surfaceWidth != width || surfaceHeight != height) {
            width = surfaceWidth
            height = surfaceHeight
            kept = allocate()
            read = allocate()
            hasKept = false
        }
        draws++
        if (!isSkippable) {
            kept?.let { readSurface(it) }
            hasKept = true
        } else if (hasKept) {
            compare()
        }
        logEverySecond()
    }

    private fun compare() {
        val keptPixels = kept ?: return
        val readPixels = read ?: return
        readSurface(readPixels)
        compared++
        if (readPixels == keptPixels) {
            return
        }
        val a = keptPixels.asIntBuffer()
        val b = readPixels.asIntBuffer()
        val pixels = (0 until width * height).count { a.get(it) != b.get(it) }
        different++
        maxPixels = maxOf(maxPixels, pixels)
    }

    private fun allocate(): ByteBuffer = ByteBuffer.allocateDirect(width * height * 4).order(ByteOrder.nativeOrder())

    private fun readSurface(pixels: ByteBuffer) {
        GLES30.glBindFramebuffer(GLES30.GL_READ_FRAMEBUFFER, 0)
        GLES30.glReadPixels(0, 0, width, height, GLES30.GL_RGBA, GLES30.GL_UNSIGNED_BYTE, pixels)
        pixels.rewind()
    }

    private fun logEverySecond() {
        val now = System.nanoTime()
        if (windowStartNs == 0L) {
            windowStartNs = now
        }
        if (now - windowStartNs < 1_000_000_000L) {
            return
        }
        DebugLog.info(LogTags.DEBUG, "SKIPSCREENCHECK: surface ${width}x$height draws $draws compared $compared different $different max_pixels $maxPixels")
        windowStartNs = now
        draws = 0
        compared = 0
        different = 0
        maxPixels = 0
    }
}
