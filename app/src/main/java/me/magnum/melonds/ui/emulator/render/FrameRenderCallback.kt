package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.domain.model.render.NO_DEPTH_FOCUS
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP

fun interface FrameRenderCallback {
    /** Presents one emulator frame; the sizes and frameSequence are 0 if the frame is not valid. */
    fun renderFrame(
        isValidFrame: Boolean,
        frameTextureId: Int,
        frameTextureWidth: Int,
        frameTextureHeight: Int,
        topScreenWidth: Int,
        topScreenMargin: Int,
        oneScreenHeight: Int,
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
        isDepthCameraValid: Boolean,
        depthFocus: Float,
        frameSequence: Long,
    ): Boolean
}
