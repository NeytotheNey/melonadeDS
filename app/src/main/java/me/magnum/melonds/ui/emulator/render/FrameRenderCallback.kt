package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.domain.model.render.NO_DEPTH_FOCUS
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP

fun interface FrameRenderCallback {
    /** Presents one emulator frame; each parameter's unit and encoding is in docs/code-notes.md. */
    fun renderFrame(
        isValidFrame: Boolean,
        frameTextureId: Int,
        frameTextureWidth: Int,
        frameTextureHeight: Int,
        topScreenWidth: Int,
        topScreenMargin: Int,
        topScreenGuardLeft: Int,
        topScreenGuardRight: Int,
        topScreenGuardTop: Int,
        topScreenGuardBottom: Int,
        overlayTextureId: Int,
        overlayScreens: Int,
        halvesAt1x: Int,
        scaleAt1x: Int,
        halfScaleAt1x: Int,
        topWingLines: Int,
        depthTextureId: Int,
        isDepthCameraValid: Boolean,
        depthFocus: Float,
        frameSequence: Long,
    ): Boolean
}
