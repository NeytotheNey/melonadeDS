package me.magnum.melonds.ui.emulator.rewind.model

import android.graphics.Bitmap
import me.magnum.melonds.utils.DsScreenshotConverter
import java.nio.ByteBuffer

class RewindSaveState(
    val buffer: ByteBuffer,
    val bufferContentSize: Long,
    val screenshotBuffer: ByteBuffer,
    val frame: Int,
    // The screenshot's size in pixels: 256x384 for the DS screens, 240x160 for a GBA game
    val screenshotWidth: Int,
    val screenshotHeight: Int,
) {
    val screenshot: Bitmap get() = DsScreenshotConverter.fromByteBufferToBitmap(screenshotBuffer, screenshotWidth, screenshotHeight)
}