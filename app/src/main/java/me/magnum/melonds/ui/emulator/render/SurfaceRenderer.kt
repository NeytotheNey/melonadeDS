package me.magnum.melonds.ui.emulator.render

import android.view.Surface
import android.view.SurfaceView
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

abstract class SurfaceRenderer {

    /**
     * Draws the frame and swaps, or does neither when the renderer finds the surface already shows it (debug.melonade.skiprepeat).
     *
     * @return Whether the draw and the swap were skipped as a repeat
     */
    abstract fun doFrame(
        glContext: GlContext,
        surfaceView: SurfaceView,
        surface: Surface?,
        surfaceWidth: Int,
        surfaceHeight: Int,
        renderer: EmulatorRenderer?,
        presentFrameWrapper: PresentFrameWrapper,
    ): Boolean

    abstract fun stop(glContext: GlContext)
}
