package me.magnum.melonds.utils

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Matrix
import android.net.Uri
import android.provider.OpenableColumns
import androidx.core.graphics.createBitmap
import androidx.core.graphics.scale
import androidx.exifinterface.media.ExifInterface
import com.caverock.androidsvg.PreserveAspectRatio
import com.caverock.androidsvg.RenderOptions
import com.caverock.androidsvg.SVG
import me.magnum.melonds.domain.model.layout.BackgroundMode
import kotlin.math.max
import kotlin.math.roundToInt

/** Loads SVG backgrounds, and raster ones for the game and the thumbnails; the layout editor and the preview load rasters with Coil. */
object BackgroundDecoder {
    const val SVG_MIME_TYPE = "image/svg+xml"

    private const val JPEG_MIME_TYPE = "image/jpeg"
    private const val SNIFF_BYTE_COUNT = 4096

    /** Whether the file at [uri] is an SVG, by MIME type, then name, then the start of its contents. */
    fun isSvg(context: Context, uri: Uri): Boolean {
        val mimeType = runCatching { context.contentResolver.getType(uri) }.getOrNull()
        if (mimeType != null) {
            // Also covers variants like image/svg or image/svg+xml-compressed
            if (mimeType.contains("svg", ignoreCase = true)) {
                return true
            }
            // Any other image type is a raster one, which saves reading the file
            if (mimeType.startsWith("image/", ignoreCase = true)) {
                return false
            }
        }

        if (SvgRasterSize.hasSvgExtension(getFileName(context, uri))) {
            return true
        }

        return runCatching {
            context.contentResolver.openInputStream(uri)?.use {
                val buffer = ByteArray(SNIFF_BYTE_COUNT)
                var length = 0
                while (length < buffer.size) {
                    val read = it.read(buffer, length, buffer.size - length)
                    if (read < 0) {
                        break
                    }
                    length += read
                }
                SvgRasterSize.looksLikeSvg(buffer, length)
            }
        }.getOrNull() ?: false
    }

    /** Parses the SVG at [uri] once so it can be rasterized at other sizes; null if it cannot be read or parsed. */
    fun parseSvg(context: Context, uri: Uri): SvgBackground? {
        return runCatching {
            context.contentResolver.openInputStream(uri)?.use { SvgBackground(SVG.getFromInputStream(it)) }
        }.onFailure {
            it.printStackTrace()
        }.getOrNull()
    }

    /** Decodes the picture at [uri] upright, sampled by its upright size, or by [sampleSizeWithoutBounds] if that can't be read; null if it cannot. */
    fun decodeRaster(context: Context, uri: Uri, sampleSizeWithoutBounds: Int?, sampleSizeFor: (width: Int, height: Int) -> Int): Bitmap? {
        return runCatching {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            runCatching {
                context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
            }.onFailure { it.printStackTrace() }

            // Of the types the background picker offers, Coil applies the EXIF orientation only to JPEG
            val transform = if (bounds.outMimeType == JPEG_MIME_TYPE) readExifTransform(context, uri) else ExifTransform.NONE
            val sampleSize = if (bounds.outWidth > 0 && bounds.outHeight > 0) {
                val (width, height) = BitmapUtils.displayedSize(bounds.outWidth, bounds.outHeight, transform.rotationDegrees)
                sampleSizeFor(width, height)
            } else {
                sampleSizeWithoutBounds ?: return null
            }

            val options = BitmapFactory.Options().apply { inSampleSize = sampleSize }
            val bitmap = context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, options) }
            // After a failed bounds read the type is only known now
            val isLateJpeg = bounds.outMimeType == null && options.outMimeType == JPEG_MIME_TYPE
            bitmap?.let { applyTransform(it, if (isLateJpeg) readExifTransform(context, uri) else transform) }
        }.onFailure {
            it.printStackTrace()
        }.getOrNull()
    }

    /** The transform in the EXIF data of the picture at [uri]; none if it can't be read, so the picture still shows. */
    private fun readExifTransform(context: Context, uri: Uri): ExifTransform {
        return runCatching {
            context.contentResolver.openInputStream(uri)?.use {
                ExifTransform.of(ExifInterface(it).getAttributeInt(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_UNDEFINED))
            }
        }.onFailure {
            it.printStackTrace()
        }.getOrNull() ?: ExifTransform.NONE
    }

    /** Mirrors and turns [bitmap] as [transform] says; a changed copy replaces [bitmap], which is recycled, also on a failure. */
    private fun applyTransform(bitmap: Bitmap, transform: ExifTransform): Bitmap {
        if (transform == ExifTransform.NONE) {
            return bitmap
        }

        val matrix = Matrix()
        if (transform.isFlipped) {
            matrix.postScale(-1f, 1f)
        }
        matrix.postRotate(transform.rotationDegrees.toFloat())
        return runCatching {
            Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, matrix, false)
        }.onSuccess {
            if (it !== bitmap) {
                bitmap.recycle()
            }
        }.onFailure {
            bitmap.recycle()
        }.getOrThrow()
    }

    private fun getFileName(context: Context, uri: Uri): String? {
        val displayName = runCatching {
            context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
                if (cursor.moveToFirst()) cursor.getString(0) else null
            }
        }.getOrNull()
        return displayName ?: uri.lastPathSegment
    }
}

/** A parsed SVG background, which can be rasterized at any size. */
class SvgBackground internal constructor(private val svg: SVG) {

    /** The SVG's width over height from its viewBox, else from width and height; null if neither. */
    val aspectRatio: Float?

    // Whether the SVG's root says how its viewBox is fitted to the viewport, which is then kept for the stretch mode
    private val hasDeclaredPreserveAspectRatio: Boolean

    init {
        hasDeclaredPreserveAspectRatio = runCatching { svg.documentPreserveAspectRatio != null }.getOrDefault(false)

        val viewBox = runCatching { svg.documentViewBox }.getOrNull()
        aspectRatio = if (viewBox != null && viewBox.width() > 0f && viewBox.height() > 0f) {
            viewBox.width() / viewBox.height()
        } else {
            val documentWidth = runCatching { svg.documentWidth }.getOrDefault(-1f)
            val documentHeight = runCatching { svg.documentHeight }.getOrDefault(-1f)
            if (documentWidth > 0f && documentHeight > 0f) {
                // Without a viewBox the content would be drawn at its own size whatever the viewport, so give it one to scale it
                svg.setDocumentViewBox(0f, 0f, documentWidth, documentHeight)
                documentWidth / documentHeight
            } else {
                null
            }
        }

        // An absolute root size would replace the render viewport, so make it fill the target as Coil's SvgDecoder does
        runCatching {
            svg.setDocumentWidth("100%")
            svg.setDocumentHeight("100%")
        }
    }

    /** Rasterizes the SVG for a [targetWidth] x [targetHeight] surface in [mode], sides at or under [maxSize]; null if it cannot. */
    fun rasterize(targetWidth: Int, targetHeight: Int, mode: BackgroundMode, maxSize: Int = Int.MAX_VALUE): Bitmap? {
        val (width, height) = SvgRasterSize.calculate(aspectRatio, targetWidth, targetHeight, mode, maxSize) ?: return null
        // Null keeps the document's own; in the fit modes the bitmap has the SVG's aspect ratio, so stretching only absorbs rounding
        val preserveAspectRatio = if (mode == BackgroundMode.STRETCH && hasDeclaredPreserveAspectRatio) null else PreserveAspectRatio.STRETCH
        return render(width, height, preserveAspectRatio)
    }

    /** Rasterizes the whole SVG keeping its ratio, longest side [size]; with no ratio it renders for a typical surface, then scales. */
    fun rasterizeThumbnail(size: Int): Bitmap? {
        val (width, height) = SvgRasterSize.thumbnailSize(aspectRatio, size) ?: return null
        if (aspectRatio != null) {
            return render(width, height, PreserveAspectRatio.STRETCH)
        }

        val surface = render(SvgRasterSize.THUMBNAIL_SURFACE_WIDTH, SvgRasterSize.THUMBNAIL_SURFACE_HEIGHT, PreserveAspectRatio.STRETCH) ?: return null
        return scaleDown(surface, width, height)
    }

    /** Scales [bitmap], which is recycled, down to [width] x [height] in steps, since one big step skips fine details. */
    private fun scaleDown(bitmap: Bitmap, width: Int, height: Int): Bitmap? {
        return runCatching {
            SvgRasterSize.downscaleSteps(bitmap.width, bitmap.height, width, height).fold(bitmap) { current, (stepWidth, stepHeight) ->
                current.scale(stepWidth, stepHeight).also {
                    if (it !== current) {
                        current.recycle()
                    }
                }
            }
        }.onFailure {
            it.printStackTrace()
        }.getOrNull()
    }

    private fun render(width: Int, height: Int, preserveAspectRatio: PreserveAspectRatio?): Bitmap? {
        val bitmap = runCatching { createBitmap(width, height) }.onFailure { it.printStackTrace() }.getOrNull()
            ?: return null

        return runCatching {
            val options = RenderOptions().viewPort(0f, 0f, width.toFloat(), height.toFloat())
            if (preserveAspectRatio != null) {
                options.preserveAspectRatio(preserveAspectRatio)
            }
            // A stale render in the layout editor can still be running when the next one starts
            synchronized(svg) {
                svg.renderToCanvas(Canvas(bitmap), options)
            }
            bitmap
        }.onFailure {
            it.printStackTrace()
            bitmap.recycle()
        }.getOrNull()
    }
}

/** The sizing and detection rules for SVG backgrounds, free of Android types. */
internal object SvgRasterSize {
    // The surface a thumbnail of an SVG with no aspect ratio stands for, which also gives that thumbnail its portrait shape
    const val THUMBNAIL_SURFACE_WIDTH = 1080
    const val THUMBNAIL_SURFACE_HEIGHT = 1920

    /** The thumbnail size with its longest side [size] for an SVG with [aspectRatio]; null if empty. */
    fun thumbnailSize(aspectRatio: Float?, size: Int): Pair<Int, Int>? {
        return fitInside(aspectRatio ?: (THUMBNAIL_SURFACE_WIDTH / THUMBNAIL_SURFACE_HEIGHT.toFloat()), size, size)
    }

    /** The sizes to scale through to a smaller size: halving while not past the target, then the target. */
    fun downscaleSteps(fromWidth: Int, fromHeight: Int, toWidth: Int, toHeight: Int): List<Pair<Int, Int>> {
        return buildList {
            var width = fromWidth
            var height = fromHeight
            while (width / 2 >= toWidth && height / 2 >= toHeight && (width / 2 != toWidth || height / 2 != toHeight)) {
                width /= 2
                height /= 2
                add(width to height)
            }
            add(toWidth to toHeight)
        }
    }

    fun hasSvgExtension(fileName: String?): Boolean {
        return fileName?.endsWith(".svg", ignoreCase = true) == true
    }

    /** Whether the first [length] bytes of a file look like the start of an SVG document. */
    fun looksLikeSvg(bytes: ByteArray, length: Int): Boolean {
        if (length <= 0) {
            return false
        }
        val text = String(bytes, 0, minOf(length, bytes.size), Charsets.UTF_8)
        return text.contains("<svg", ignoreCase = true)
    }

    /** The bitmap size for an SVG at [aspectRatio] on a [targetWidth] x [targetHeight] surface in [mode], at or under [maxSize]. */
    fun calculate(aspectRatio: Float?, targetWidth: Int, targetHeight: Int, mode: BackgroundMode, maxSize: Int): Pair<Int, Int>? {
        val size = if (mode == BackgroundMode.STRETCH) {
            if (targetWidth <= 0 || targetHeight <= 0) null else targetWidth to targetHeight
        } else {
            fitInside(aspectRatio, targetWidth, targetHeight)
        } ?: return null

        return clampToMaxSize(size.first, size.second, maxSize)
    }

    /** The largest size with [aspectRatio] that fits [maxWidth] x [maxHeight], or the whole size with no ratio; null if empty. */
    fun fitInside(aspectRatio: Float?, maxWidth: Int, maxHeight: Int): Pair<Int, Int>? {
        if (maxWidth <= 0 || maxHeight <= 0) {
            return null
        }
        if (aspectRatio == null || !aspectRatio.isFinite() || aspectRatio <= 0f) {
            return maxWidth to maxHeight
        }

        return if (maxWidth / maxHeight.toFloat() > aspectRatio) {
            // Limited by the height
            max(1, (maxHeight * aspectRatio).roundToInt()).coerceAtMost(maxWidth) to maxHeight
        } else {
            maxWidth to max(1, (maxWidth / aspectRatio).roundToInt()).coerceAtMost(maxHeight)
        }
    }

    /** Scales [width] x [height] down, keeping its ratio, until neither side is over [maxSize]. */
    fun clampToMaxSize(width: Int, height: Int, maxSize: Int): Pair<Int, Int> {
        if (maxSize <= 0 || (width <= maxSize && height <= maxSize)) {
            return width to height
        }
        val scale = maxSize / max(width, height).toFloat()
        return max(1, (width * scale).roundToInt()).coerceAtMost(maxSize) to max(1, (height * scale).roundToInt()).coerceAtMost(maxSize)
    }
}

/** What makes a picture with an EXIF orientation upright: a horizontal mirroring if [isFlipped], then a clockwise turn. */
internal data class ExifTransform(val rotationDegrees: Int, val isFlipped: Boolean) {
    companion object {
        val NONE = ExifTransform(0, false)

        fun of(orientation: Int): ExifTransform {
            return when (orientation) {
                ExifInterface.ORIENTATION_FLIP_HORIZONTAL -> ExifTransform(0, true)
                ExifInterface.ORIENTATION_ROTATE_180 -> ExifTransform(180, false)
                ExifInterface.ORIENTATION_FLIP_VERTICAL -> ExifTransform(180, true)
                ExifInterface.ORIENTATION_TRANSPOSE -> ExifTransform(270, true)
                ExifInterface.ORIENTATION_ROTATE_90 -> ExifTransform(90, false)
                ExifInterface.ORIENTATION_TRANSVERSE -> ExifTransform(90, true)
                ExifInterface.ORIENTATION_ROTATE_270 -> ExifTransform(270, false)
                else -> NONE
            }
        }
    }
}
