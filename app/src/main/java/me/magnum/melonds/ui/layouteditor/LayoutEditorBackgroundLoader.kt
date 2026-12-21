package me.magnum.melonds.ui.layouteditor

import android.view.View
import android.widget.ImageView
import android.widget.Toast
import androidx.lifecycle.findViewTreeLifecycleOwner
import androidx.lifecycle.lifecycleScope
import coil.dispose
import coil.load
import coil.memory.MemoryCache
import coil.request.SuccessResult
import coil.result
import coil.size.Scale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.extensions.setBackgroundMode
import me.magnum.melonds.impl.diagnostics.SvgTimingLog
import me.magnum.melonds.utils.BackgroundDecoder
import me.magnum.melonds.utils.SvgBackground

/** Loads the editor's background into [imageView]; [host] gives the window and lifecycle, and must forward its attach and detach. */
class LayoutEditorBackgroundLoader(
    private val host: View,
    private val imageView: ImageView,
) {

    // An SVG background being shown, kept parsed so it can be rasterized again at each new size of the background view
    private class ShownSvgBackground(
        val svg: SvgBackground,
        val mode: BackgroundMode,
        private val name: String?,
        private var isSvgNanos: Long,
        private var parseNanos: Long?,
    ) {
        private var lastRenderedWidth = 0
        private var lastRenderedHeight = 0

        /** Logs the timing of a finished render; the first also reports the file read time; old-size renders can overlap newer ones. */
        @Synchronized
        fun logRender(width: Int, height: Int, rasterNanos: Long) {
            SvgTimingLog.log(
                source = SvgTimingLog.SOURCE_EDITOR,
                backgroundName = name,
                lastWidth = lastRenderedWidth,
                lastHeight = lastRenderedHeight,
                width = width,
                height = height,
                isSvgNanos = isSvgNanos,
                parseNanos = parseNanos,
                rasterNanos = rasterNanos,
            )
            isSvgNanos = 0L
            parseNanos = null
            lastRenderedWidth = width
            lastRenderedHeight = height
        }
    }

    // What was found out from a background's file, and how long each part took
    private class BackgroundFileLoad(val isSvg: Boolean, val svg: SvgBackground?, val isSvgNanos: Long, val parseNanos: Long)

    private val context get() = host.context
    // Finds out whether the background is an SVG and parses it
    private var backgroundLoadJob: Job? = null
    // The background whose load has not finished, started again on attach since detaching cancels it; SVG rendering is not part of this
    private var unfinishedBackground: RuntimeBackground? = null
    private var svgRenderJob: Job? = null
    // Null while a raster background, or none, is shown
    private var shownSvgBackground: ShownSvgBackground? = null
    // Size of the background view the SVG background was last rasterized for
    private var svgRenderedSize: Pair<Int, Int>? = null
    // The raster background shown or loading, loaded again for each new size of the background view since its bitmap has the view's size
    private var rasterBackground: RuntimeBackground? = null

    init {
        imageView.addOnLayoutChangeListener { _, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom ->
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
                renderSvgBackground()
                // The request keeps only the cache key of the shown bitmap, not the bitmap, so it is freed once the new one replaces it in the cache
                rasterBackground?.let { loadRasterBackground(it, placeholderKey = (imageView.result as? SuccessResult)?.memoryCacheKey) }
            }
        }
    }

    fun onAttached() {
        val backgroundToReload = unfinishedBackground
        if (backgroundToReload != null) {
            update(backgroundToReload)
        } else {
            // Detaching cancels a render that may not have finished; does nothing until the view has a size
            renderSvgBackground()
        }
    }

    fun onDetached() {
        backgroundLoadJob?.cancel()
        backgroundLoadJob = null
        svgRenderJob?.cancel()
        svgRenderJob = null
        // Not rendered for any size anymore, so a shown SVG background is rendered again if the view is laid out again
        svgRenderedSize = null
    }

    fun update(background: RuntimeBackground) {
        // Drops whatever is still loading or rendering for the previous background, so it can't replace this one
        backgroundLoadJob?.cancel()
        backgroundLoadJob = null
        svgRenderJob?.cancel()
        svgRenderJob = null
        shownSvgBackground = null
        svgRenderedSize = null
        rasterBackground = null

        val uri = background.background?.uri
        if (uri == null) {
            unfinishedBackground = null
            loadRasterBackground(background)
            return
        }

        unfinishedBackground = background
        val scope = host.findViewTreeLifecycleOwner()?.lifecycleScope
        if (scope == null) {
            // Without a window it may just not have found its owner yet, so attaching loads it
            if (host.isAttachedToWindow) {
                loadRasterBackground(background)
            }
            return
        }

        // Finding out whether it's an SVG reads the file, so do it off the main thread and keep an older raster load from landing meanwhile
        imageView.dispose()
        backgroundLoadJob = scope.launch {
            val load = withContext(Dispatchers.IO) {
                val isSvgStartNanos = System.nanoTime()
                val isSvg = BackgroundDecoder.isSvg(context, uri)
                val isSvgEndNanos = System.nanoTime()
                val svg = if (isSvg) BackgroundDecoder.parseSvg(context, uri) else null
                BackgroundFileLoad(isSvg, svg, isSvgEndNanos - isSvgStartNanos, System.nanoTime() - isSvgEndNanos)
            }
            val svg = load.svg

            when {
                !load.isSvg -> loadRasterBackground(background)
                svg == null -> {
                    unfinishedBackground = null
                    imageView.setImageDrawable(null)
                    Toast.makeText(context, R.string.layout_background_load_failed, Toast.LENGTH_LONG).show()
                }
                else -> {
                    unfinishedBackground = null
                    shownSvgBackground = ShownSvgBackground(svg, background.mode, background.background.name, load.isSvgNanos, load.parseNanos)
                    renderSvgBackground()
                }
            }
        }
    }

    /** Rasterizes the SVG background at the view's current size unless already done; called on each size change to stay sharp. */
    private fun renderSvgBackground() {
        val shownBackground = shownSvgBackground ?: return
        val width = imageView.width - imageView.paddingLeft - imageView.paddingRight
        val height = imageView.height - imageView.paddingTop - imageView.paddingBottom
        // Not laid out yet; the layout change listener calls this again once it is
        if (width <= 0 || height <= 0) {
            return
        }

        val size = width to height
        if (svgRenderedSize == size) {
            return
        }
        val scope = host.findViewTreeLifecycleOwner()?.lifecycleScope ?: return

        svgRenderedSize = size
        svgRenderJob?.cancel()
        svgRenderJob = scope.launch {
            val bitmap = withContext(Dispatchers.Default) {
                val rasterStartNanos = System.nanoTime()
                shownBackground.svg.rasterize(width, height, shownBackground.mode)?.also {
                    shownBackground.logRender(width, height, System.nanoTime() - rasterStartNanos)
                }
            }

            // A newer background or size took over while this one was rendering
            if (shownSvgBackground !== shownBackground || svgRenderedSize != size) {
                bitmap?.recycle()
                return@launch
            }

            if (bitmap == null) {
                Toast.makeText(context, R.string.layout_background_load_failed, Toast.LENGTH_LONG).show()
                return@launch
            }

            imageView.setImageBitmap(bitmap)
            imageView.setBackgroundMode(shownBackground.mode)
        }
    }

    private fun loadRasterBackground(background: RuntimeBackground, placeholderKey: MemoryCache.Key? = null) {
        val uri = background.background?.uri
        if (uri == null) {
            imageView.dispose()
            imageView.setImageDrawable(null)
            return
        }

        // Set before the load, so a size change while it runs loads it again at the new size
        rasterBackground = background
        imageView.load(uri) {
            // A crossfade drawable reports the larger size of both images, which setBackgroundMode would read
            crossfade(false)
            // Stretch covers the view on both sides, so its bitmap must be at least the view's size; the other modes fit inside it
            scale(if (background.mode == BackgroundMode.STRETCH) Scale.FILL else Scale.FIT)
            placeholderMemoryCacheKey(placeholderKey)
            listener(
                onSuccess = { _, _ ->
                    onRasterLoadFinished(background)
                    imageView.setBackgroundMode(background.mode)
                },
                onError = { _, result ->
                    onRasterLoadFinished(background)
                    if (rasterBackground === background) {
                        rasterBackground = null
                    }
                    result.throwable.printStackTrace()
                    Toast.makeText(context, R.string.layout_background_load_failed, Toast.LENGTH_LONG).show()
                },
            )
        }
    }

    private fun onRasterLoadFinished(background: RuntimeBackground) {
        if (unfinishedBackground === background) {
            unfinishedBackground = null
        }
    }
}
