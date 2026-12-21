package me.magnum.melonds.ui.emulator.render

import android.view.Surface
import android.view.SurfaceView
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

abstract class SurfaceRenderer {

    /** Draws the frame and swaps, or neither when the surface already shows it; returns true if skipped as a repeat. */
    abstract fun doFrame(
        glContext: GlContext,
        surfaceView: SurfaceView,
        surface: Surface?,
        surfaceEvents: Int,
        surfaceWidth: Int,
        surfaceHeight: Int,
        renderer: EmulatorRenderer?,
        presentFrameWrapper: PresentFrameWrapper,
    ): Boolean

    abstract fun stop(glContext: GlContext)
}
