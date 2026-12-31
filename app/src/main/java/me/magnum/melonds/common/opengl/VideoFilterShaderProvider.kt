package me.magnum.melonds.common.opengl

import me.magnum.melonds.common.opengl.shaders.PixelArtFilterShaders
import me.magnum.melonds.common.opengl.shaders.ScreenShaders
import me.magnum.melonds.common.opengl.shaders.SmoothFilterShaders
import me.magnum.melonds.domain.model.VideoFiltering

object VideoFilterShaderProvider {
    private val NO_FILTER = VideoFilter(ScreenShaders.NoFilterShader)

    private val FILTER_MAP = mapOf(
        VideoFiltering.NONE to NO_FILTER,
        // Sharp and Linear take one LINEAR sample per pixel with no pre-pass, so they can deband in the shader.
        VideoFiltering.LINEAR to VideoFilter(SmoothFilterShaders.LinearShader, canFoldDeband = true),
        VideoFiltering.XBR2 to VideoFilter(PixelArtFilterShaders.XbrShader),
        VideoFiltering.HQ2X to VideoFilter(PixelArtFilterShaders.Hq2xShader),
        VideoFiltering.HQ4X to VideoFilter(PixelArtFilterShaders.Hq4xShader),
        VideoFiltering.QUILEZ to VideoFilter(SmoothFilterShaders.QuilezShader),
        VideoFiltering.LCD to VideoFilter(SmoothFilterShaders.LcdShader),
        VideoFiltering.SCANLINES to VideoFilter(SmoothFilterShaders.ScanlinesShader),
        VideoFiltering.SCALE2X to VideoFilter(PixelArtFilterShaders.Scale2xShader),
        // FXAA runs once per frame texel as a pre-pass, then Quilez scales the result up smoothly
        VideoFiltering.FXAA to VideoFilter(SmoothFilterShaders.QuilezShader, listOf(FilterPrePass("FxaaPrePassShader", SmoothFilterShaders.FxaaPrePassShader))),
        VideoFiltering.SHARP to VideoFilter(SmoothFilterShaders.SharpShader, canFoldDeband = true),
        // MMPX doubles the frame texture, then Sharp scales that to the screen with every pixel the same size.
        VideoFiltering.MMPX to VideoFilter(
            SmoothFilterShaders.SharpShader,
            listOf(FilterPrePass("MmpxPrePassShader", PixelArtFilterShaders.MmpxPrePassShader, scale = 2, nativeResolutionOnly = true)),
        ),
    )

    /** The filter for [filtering]; the deband pre-pass runs first unless the screen shader folds it in. */
    fun getFilter(filtering: VideoFiltering, deband: Boolean = false): VideoFilter {
        val filter = FILTER_MAP[filtering] ?: NO_FILTER
        if (!deband) {
            return filter
        }
        return VideoFilter(filter.screenShader, filter.prePasses, filter.canFoldDeband, deband = true)
    }
}
