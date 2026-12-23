package me.magnum.melonds.ui.common.component.romlist

import android.graphics.Bitmap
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
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.unit.DpSize
import coil.imageLoader
import coil.memory.MemoryCache
import coil.request.ImageRequest
import coil.size.Precision
import coil.size.Scale
import me.magnum.melonds.domain.model.rom.GameCover
import java.io.File
import kotlin.math.roundToInt

/** The picture of [cover], decoded to the size of its [slot]; null without a cover, while it loads, or when it can't be loaded. */
@Composable
internal fun rememberCover(cover: GameCover?, slot: DpSize, scale: Scale): Painter? {
    if (cover == null) {
        return null
    }
    if (LocalInspectionMode.current) {
        // Previews can't load files
        return remember(cover) { BrushPainter(previewArtBrush(cover)) }
    }

    val context = LocalContext.current
    val imageLoader = context.imageLoader
    val (width, height) = with(LocalDensity.current) { slot.width.toPx().roundToInt() to slot.height.toPx().roundToInt() }
    if (width <= 0 || height <= 0) {
        return null
    }
    val key = MemoryCache.Key("cover|${cover.path}|${cover.modifiedAt}|$width|$height|$scale")
    // Kept while another size loads, and one already in memory shows in the first frame
    var bitmap by remember(cover) { mutableStateOf<Bitmap?>(imageLoader.memoryCache?.get(key)?.bitmap) }
    LaunchedEffect(key) {
        val request = ImageRequest.Builder(context)
            .data(File(cover.path))
            .memoryCacheKey(key)
            .size(width, height)
            .scale(scale)
            // A cover smaller than its slot isn't worth a larger bitmap
            .precision(Precision.INEXACT)
            .build()
        bitmap = (imageLoader.execute(request).drawable as? BitmapDrawable)?.bitmap
    }
    return remember(bitmap) { bitmap?.let { BitmapPainter(it.asImageBitmap()) } }
}
