package me.magnum.melonds.domain.model

data class RendererConfiguration(
    val renderer: VideoRenderer,
    val videoFiltering: VideoFiltering,
    // Deband in front of or inside the filter (any renderer); the "Smooth gradients" switch, which also turns on colorDithering
    val deband: Boolean,
    // Always false: the "DS screen colors" switch is gone from the settings (SharedPreferencesSettingsRepository.isDsScreenColorsEnabled)
    val dsScreenColors: Boolean,
    // The setting only; SessionLayouts applies it to GBA games alone
    val gbaScreenColors: Boolean,
    val screenShadow: Boolean,
    val threadedRendering: Boolean,
    // Draws 2D layers on their own thread (read natively)
    val threaded2dRendering: Boolean,
    // Redo display capture at internal resolution (OpenGL/compute, read natively)
    val hiresCapture: Boolean,
    // Smooth 2D edges in the compositor (OpenGL/compute at 2x and up, read natively)
    val filter2d: Boolean,
    private val internalResolutionScaling: Int,
    // Draw the games' edge marking, the outlines around 3D models (OpenGL/compute; software always does; read natively by name)
    val edgeMarking: Boolean = true,
    // Draw rotated and scaled 2D layers at the internal resolution, the GPU 2D shadow in mode 1 (OpenGL/compute at 2x to 6x, read natively)
    val sharperRotated2d: Boolean = false,
    // Compute 3D depth at full precision instead of the DS's steps (GPU::PreciseDepth, any renderer, read natively)
    val preciseDepth: Boolean = false,
    // The OpenGL floor seams fix, "Fix floor seams" (GPU::GLSeams 3; read natively, which only OpenGL and Vulkan draw)
    val glSeams: Boolean = false,
) {

    // Dither polygon gradients (Compute and SporkGL only); a field because native code reads it by name.
    val colorDithering: Boolean = deband && (renderer == VideoRenderer.COMPUTE || renderer == VideoRenderer.SPORKGL)

    val resolutionScaling get() = when (renderer) {
        VideoRenderer.SOFTWARE -> 1
        VideoRenderer.OPENGL, VideoRenderer.VULKAN -> internalResolutionScaling
        // SporkGL too: its fallback renders need Compute's buffers at the same size
        VideoRenderer.COMPUTE, VideoRenderer.SPORKGL -> internalResolutionScaling.coerceAtMost(MAX_COMPUTE_RESOLUTION_SCALING)
    }

    companion object {
        /** The 12x and 16x settings run Compute at 8x, since its work buffers and GPU time grow with pixel count. */
        const val MAX_COMPUTE_RESOLUTION_SCALING = 8
    }
}