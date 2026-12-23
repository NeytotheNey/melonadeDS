package me.magnum.melonds.ui.emulator.pause

import android.graphics.Bitmap
import android.graphics.Rect
import android.os.Handler
import android.view.PixelCopy
import android.view.SurfaceView
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.core.graphics.createBitmap
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.Rect as LayoutRect
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.getOneScreenDrawing
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import kotlin.coroutines.resume
import kotlin.math.roundToInt

// Taller than any screen's shape at SCREEN_WIDTH columns, against a layout with a sliver of a screen
private const val MAX_ROWS = 512
private const val STEPS = 5

/** A surface the game draws on and the layout that says where its screens are on it. */
internal class GameSurface(val layoutView: RuntimeLayoutView, val surfaceView: SurfaceView)

/** One of the game's screens as it stands on a surface, to be copied [columns] pixels wide. */
internal class ShownScreen(val surfaceView: SurfaceView, val area: Rect, val columns: Int)

/** The screens the player sees now, the DS's top one first, each from the first of [surfaces] that shows it; main thread. */
internal fun findShownScreens(surfaces: List<GameSurface>, system: RomSystem?): List<ShownScreen> {
    if (system == RomSystem.GBA) {
        return listOfNotNull(surfaces.firstNotNullOfOrNull { surface ->
            // As DSRenderer draws a one-screen frame
            val component = surface.layoutView.getLayoutComponentView(LayoutComponent.TOP_SCREEN)?.getRect()
            surface.shownScreen(getOneScreenDrawing(component, GBA_SCREEN_WIDTH, GBA_SCREEN_HEIGHT).topScreen?.drawRect, GBA_SCREEN_WIDTH)
        })
    }
    return listOf(true, false).mapNotNull { isTopScreen ->
        surfaces.firstNotNullOfOrNull { it.shownScreen(it.layoutView.getDsScreenRect(isTopScreen), SCREEN_WIDTH) }
    }
}

private fun GameSurface.shownScreen(drawRect: LayoutRect?, columns: Int): ShownScreen? {
    val area = drawRect?.let { clipToSurface(it, surfaceView.width, surfaceView.height) } ?: return null
    return ShownScreen(surfaceView, Rect(area.x, area.y, area.right, area.bottom), columns)
}

/** The part of [area] on a surface of [width] x [height], or null when nothing of it shows there. */
internal fun clipToSurface(area: LayoutRect, width: Int, height: Int): LayoutRect? {
    val left = area.x.coerceAtLeast(0)
    val top = area.y.coerceAtLeast(0)
    val shown = LayoutRect(left, top, minOf(area.right, width) - left, minOf(area.bottom, height) - top)
    return shown.takeIf { it.width > 0 && it.height > 0 }
}

/** Copies [screen] from the last frame on its surface and reduces it to a few grays; null when there is no frame or nothing on it. */
internal suspend fun captureFrozenScreen(screen: ShownScreen, handler: Handler): ImageBitmap? = withContext(Dispatchers.IO) {
    val rows = (screen.columns * screen.area.height() / screen.area.width().toFloat()).roundToInt().coerceIn(1, MAX_ROWS)
    val bitmap = createBitmap(screen.columns, rows)
    val result = copyPixels(screen, bitmap, handler)
    if (result != PixelCopy.SUCCESS) {
        DebugLog.warn(DebugLog.TAG, "Could not copy the frame for the pause menu: $result")
        return@withContext null
    }
    // The surface's alpha is whatever the renderer left there
    bitmap.setHasAlpha(false)
    val pixels = IntArray(screen.columns * rows)
    bitmap.getPixels(pixels, 0, screen.columns, 0, 0, screen.columns, rows)
    if (!reduceToGraySteps(pixels)) return@withContext null
    bitmap.setPixels(pixels, 0, screen.columns, 0, 0, screen.columns, rows)
    bitmap.asImageBitmap()
}

// Off the main thread, as the request itself waits for the copy before Android 14
private suspend fun copyPixels(screen: ShownScreen, bitmap: Bitmap, handler: Handler): Int = suspendCancellableCoroutine { continuation ->
    try {
        PixelCopy.request(screen.surfaceView.holder.surface, screen.area, bitmap, { continuation.resume(it) }, handler)
    } catch (e: RuntimeException) {
        // Thrown when the surface is gone or goes meanwhile
        DebugLog.warn(DebugLog.TAG, "The game's surface can't be copied", e)
        continuation.resume(PixelCopy.ERROR_SOURCE_INVALID)
    }
}

/** Turns [pixels] into [STEPS] grays by their luminance, black to white; false when one gray would fill the whole picture. */
internal fun reduceToGraySteps(pixels: IntArray): Boolean {
    var differs = false
    for (index in pixels.indices) {
        val pixel = pixels[index]
        val luminance = ((pixel shr 16 and 0xFF) * 77 + (pixel shr 8 and 0xFF) * 150 + (pixel and 0xFF) * 29) shr 8
        val gray = luminance * STEPS / 256 * 255 / (STEPS - 1)
        pixels[index] = 0xFF000000.toInt() or gray * 0x010101
        differs = differs || pixels[index] != pixels[0]
    }
    return differs
}
