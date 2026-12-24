package me.magnum.melonds.ui.common.component.romlist

import android.graphics.Bitmap
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.drawable.BitmapDrawable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.graphics.painter.BrushPainter
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.core.graphics.applyCanvas
import androidx.core.graphics.createBitmap
import coil.imageLoader
import coil.memory.MemoryCache
import coil.request.ImageRequest
import coil.size.Precision
import coil.size.Scale
import coil.size.Size
import coil.transform.Transformation
import me.magnum.melonds.domain.model.rom.GameCover
import java.io.File
import java.nio.ByteBuffer
import kotlin.math.roundToInt

// With this much blur in so few pixels, no pixel grid shows once the picture fills a screen
internal const val BACKDROP_SIZE = 64
private const val BLUR_RADIUS = 2
private const val BLUR_PASSES = 3
private const val CHANNELS = 4

/** What a load for a backdrop ended with: the small blurred [picture], or null when the cover can't be loaded. */
internal class CoverBackdrop(val picture: Painter?)

/** The backdrop made of [cover], for stretching to any size; null without a cover or while it loads. */
@Composable
internal fun rememberCoverBackdrop(cover: GameCover?): CoverBackdrop? {
    if (cover == null) {
        return null
    }
    if (LocalInspectionMode.current) {
        // Previews can't load files
        return remember(cover) { CoverBackdrop(BrushPainter(previewArtBrush(cover))) }
    }

    val context = LocalContext.current
    val imageLoader = context.imageLoader
    val key = MemoryCache.Key("cover|${cover.path}|${cover.modifiedAt}|backdrop")
    // One already in memory shows in the first frame
    var backdrop by remember(cover) { mutableStateOf(imageLoader.memoryCache?.get(key)?.let { backdropOf(it.bitmap) }) }
    LaunchedEffect(key) {
        if (backdrop != null) return@LaunchedEffect
        val request = ImageRequest.Builder(context)
            .data(File(cover.path))
            .memoryCacheKey(key)
            .size(BACKDROP_SIZE)
            .scale(Scale.FIT)
            .precision(Precision.INEXACT)
            .transformations(BackdropBlur)
            .build()
        backdrop = backdropOf((imageLoader.execute(request).drawable as? BitmapDrawable)?.bitmap)
    }
    return backdrop
}

/** The picture of [rememberCoverBackdrop], with the last cover's in its place while the next one's loads, so that nothing shows without one for a moment. */
@Composable
internal fun rememberLastBackdrop(cover: GameCover?): Painter? {
    val backdrop = rememberCoverBackdrop(cover)
    val last = remember { arrayOfNulls<CoverBackdrop>(1) }
    if (backdrop != null || cover == null) last[0] = backdrop
    return last[0]?.picture
}

private fun backdropOf(bitmap: Bitmap?) = CoverBackdrop(bitmap?.let { BitmapPainter(it.asImageBitmap()) })

/** Runs on Coil's own threads, and has it decode to a bitmap that the CPU can read. */
private object BackdropBlur : Transformation {
    override val cacheKey = "backdrop"

    override suspend fun transform(input: Bitmap, size: Size): Bitmap = blurredCopy(input, input.width, input.height)
}

/** A blurred copy of [input], [width] x [height] pixels large and in the colors that [filter] turns its own into. */
internal fun blurredCopy(input: Bitmap, width: Int, height: Int, filter: ColorFilter? = null): Bitmap {
    val paint = Paint(Paint.FILTER_BITMAP_FLAG).apply { colorFilter = filter }
    // Drawn, as a cover with 16 bits a channel is decoded as such
    val output = createBitmap(width, height).applyCanvas { drawBitmap(input, null, Rect(0, 0, width, height), paint) }
    val pixels = ByteBuffer.allocate(output.byteCount)
    output.copyPixelsToBuffer(pixels)
    output.copyPixelsFromBuffer(ByteBuffer.wrap(blurPixels(pixels.array(), width, height)))
    return output
}

/** Blurs [pixels] of four bytes each, about as a Gaussian blur of 2.4 pixels would; the edge goes on outside, and clear pixels don't darken others as long as the colors are premultiplied. */
internal fun blurPixels(pixels: ByteArray, width: Int, height: Int): ByteArray {
    val picture = FloatArray(pixels.size) { (pixels[it].toInt() and 0xFF).toFloat() }
    val across = FloatArray(pixels.size)
    repeat(BLUR_PASSES) {
        averageLines(picture, across, lines = height, lineStep = width * CHANNELS, length = width, step = CHANNELS)
        averageLines(across, picture, lines = width, lineStep = CHANNELS, length = height, step = width * CHANNELS)
    }
    return ByteArray(pixels.size) { picture[it].roundToInt().toByte() }
}

/** Sets each value in [to] to the average of those around it in its line of [from]. */
private fun averageLines(from: FloatArray, to: FloatArray, lines: Int, lineStep: Int, length: Int, step: Int) {
    for (line in 0 until lines) {
        for (channel in 0 until CHANNELS) {
            val start = line * lineStep + channel
            for (index in 0 until length) {
                var sum = 0f
                for (near in index - BLUR_RADIUS..index + BLUR_RADIUS) sum += from[start + near.coerceIn(0, length - 1) * step]
                to[start + index * step] = sum / (BLUR_RADIUS * 2 + 1)
            }
        }
    }
}
