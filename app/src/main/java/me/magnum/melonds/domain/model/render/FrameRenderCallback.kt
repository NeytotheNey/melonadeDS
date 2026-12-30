package me.magnum.melonds.domain.model.render

fun interface FrameRenderCallback {
    /** Presents one emulator frame and returns RESULT_* bits; the sizes and frameSequence are 0 if the frame is not valid. */
    fun renderFrame(
        isValidFrame: Boolean,
        frameTextureId: Int,
        frameTextureWidth: Int,
        frameTextureHeight: Int,
        topScreenWidth: Int,
        topScreenMargin: Int,
        oneScreenHeight: Int,
        viewOffsetX: Int,
        viewOffsetY: Int,
        topScreenGuardLeft: Int,
        topScreenGuardRight: Int,
        topScreenGuardTop: Int,
        topScreenGuardBottom: Int,
        overlayTextureId: Int,
        overlayScreens: Int,
        halvesAt1x: Int,
        drawnHalves: Int,
        scaleAt1x: Int,
        halfScaleAt1x: Int,
        topWingLines: Int,
        depthTextureId: Int,
        isDepthPending: Boolean,
        isDepthCameraValid: Boolean,
        depthFocus: Float,
        frameSequence: Long,
        topPictureId: Long,
        bottomPictureId: Long,
    ): Int

    companion object {
        // Must match RENDER_RESULT_* in MelonDSAndroidJNI.cpp: every surface can draw screens at 1x, and every surface skipped its draw
        const val RESULT_HALVES_AT_1X = 1
        const val RESULT_ALL_SKIPPED = 2
    }
}
