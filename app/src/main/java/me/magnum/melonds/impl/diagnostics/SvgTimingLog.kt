package me.magnum.melonds.impl.diagnostics

import me.magnum.melonds.BuildConfig
import java.util.Locale

/** One logcat line per SVG background load or rasterize, for benchmarking; debug builds, or release with the debug log. */
internal object SvgTimingLog {
    const val SOURCE_RENDERER = "renderer"
    const val SOURCE_THUMBNAIL = "thumbnail"
    const val SOURCE_EDITOR = "editor"

    /** Timings of one SVG rasterization; [lastWidth] and [lastHeight] are 0 the first time. */
    fun log(
        source: String,
        backgroundName: String?,
        lastWidth: Int,
        lastHeight: Int,
        width: Int,
        height: Int,
        isSvgNanos: Long,
        parseNanos: Long?,
        rasterNanos: Long,
        uploadNanos: Long? = null,
    ) {
        if (!BuildConfig.DEBUG && !DebugLog.isEnabled) {
            return
        }

        val loadKind = loadKind(lastWidth, lastHeight, width, height)
        DebugLog.info(LogTags.SVG, formatLine(source, backgroundName, loadKind, width, height, isSvgNanos, parseNanos, rasterNanos, uploadNanos))
    }

    /** "first", "resize" (new size) or "reload" (same size, after a mode or GL context change). */
    fun loadKind(lastWidth: Int, lastHeight: Int, width: Int, height: Int): String {
        return when {
            lastWidth <= 0 || lastHeight <= 0 -> "first"
            lastWidth != width || lastHeight != height -> "resize"
            else -> "reload"
        }
    }

    fun formatLine(
        source: String,
        backgroundName: String?,
        loadKind: String,
        width: Int,
        height: Int,
        isSvgNanos: Long,
        parseNanos: Long?,
        rasterNanos: Long,
        uploadNanos: Long?,
    ): String {
        val totalNanos = isSvgNanos + (parseNanos ?: 0L) + rasterNanos + (uploadNanos ?: 0L)
        return buildString {
            append(source)
            append(" bg=\"").append(backgroundName).append('"')
            append(" load=").append(loadKind)
            append(" target=").append(width).append('x').append(height)
            append(" isSvg=").append(formatMillis(isSvgNanos))
            append(" parse=").append(parseNanos?.let { formatMillis(it) } ?: "cached")
            append(" raster=").append(formatMillis(rasterNanos))
            if (uploadNanos != null) {
                append(" upload=").append(formatMillis(uploadNanos))
            }
            append(" total=").append(formatMillis(totalNanos))
        }
    }

    private fun formatMillis(nanos: Long): String {
        return String.format(Locale.US, "%.1fms", nanos / 1_000_000.0)
    }
}
