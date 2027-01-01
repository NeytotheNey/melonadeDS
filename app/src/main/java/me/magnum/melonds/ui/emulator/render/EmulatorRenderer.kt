package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.common.opengl.BottomDraw
import me.magnum.melonds.common.opengl.EffectPrograms
import me.magnum.melonds.common.opengl.SharedPrePassOutput
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration

interface EmulatorRenderer {
    fun updateRendererConfiguration(newRendererConfiguration: RuntimeRendererConfiguration?)

    /** [listener] runs after each change to what the renderer draws, on the thread that made it. */
    fun setRedrawListener(listener: Runnable) {}

    /** [shared] holds the pre-pass output of the present being drawn, which surfaces of one present draw in turn. */
    fun setSharedPrePassOutput(shared: SharedPrePassOutput) {}

    /** [programs] are the Lua effects', which the surfaces of one present context share. */
    fun setEffectPrograms(programs: EffectPrograms) {}
    fun onSurfaceCreated()
    fun onSurfaceChanged(width: Int, height: Int)
    /** Draws the frame, or skips it when [mayKeepLastDraw] and it would draw what the last draw did (skiprepeat, skipscreen); returns true if skipped. */
    fun drawFrame(presentFrameWrapper: PresentFrameWrapper, mayKeepLastDraw: Boolean): Boolean

    /** Whether [drawFrame] would skip this frame with nothing to update, read without GL; render thread only. */
    fun isUnchangedRepeat(presentFrameWrapper: PresentFrameWrapper): Boolean = false

    /** Whether coming frames may have screens drawn at 1x; a renderer must still draw them correctly when false; render thread only. */
    fun canDrawHalvesAt1x(): Boolean = false

    /** The native-size multiple of a screen's middle columns, rounded up, for the output cap; 0 for none; render thread only. */
    fun outputScaleNeed(): Int = 0

    /** Whether this renderer debands the frame it shows, for the output cap; render thread only. */
    fun debandsOutput(): Boolean = false

    /** Which DS screens this renderer shows (OVERLAY_SCREEN_* bits, 0 when none); render thread only. */
    fun shownScreens(): Int = 0

    /** This renderer's draw of the bottom screen, null when it never shows it; render thread only. */
    val bottomDraw: BottomDraw?
        get() = null

    /** Frees the renderer's GL objects when it won't draw again; call on the render thread with the GL context current. */
    fun release()

    /** Takes the renderer's Kotlin GL objects out of the GPU memory count when [release] can't run, as no context could be made current. */
    fun forgetGpuMemory() {}
}