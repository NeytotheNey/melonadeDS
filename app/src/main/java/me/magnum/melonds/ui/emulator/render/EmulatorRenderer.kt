package me.magnum.melonds.ui.emulator.render

import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration

interface EmulatorRenderer {
    fun updateRendererConfiguration(newRendererConfiguration: RuntimeRendererConfiguration?)
    fun setLeftRotationEnabled(enabled: Boolean)
    fun onSurfaceCreated()
    fun onSurfaceChanged(width: Int, height: Int)
    /**
     * Draws the frame, or with [mayKeepLastDraw] (the surface shows this renderer's last draw) and debug.melonade.skiprepeat on, nothing
     * when that draw would come out the same. Returns whether it skipped the draw as a repeat, so the caller doesn't swap.
     */
    fun drawFrame(presentFrameWrapper: PresentFrameWrapper, mayKeepLastDraw: Boolean): Boolean

    /**
     * Whether the frames that come next can have screens the compositor drew at 1x (PresentFrameWrapper.halvesAt1x, debug.melonade.comp1x)
     * without changing what's shown. A renderer must still draw such a frame properly when this is false, as the emulator only learns it a few
     * frames later. Render thread only.
     */
    fun canDrawHalvesAt1x(): Boolean = false

    /**
     * How many times the native size (SCREEN_WIDTH x SCREEN_HEIGHT) this renderer shows a screen's middle columns at, rounded up, over the
     * screens it shows, for the output cap (GPU::OutputCap, on by default): the frame's scale is capped by the largest one over every surface. 0 for
     * none, as with a renderer that doesn't show the frame. Render thread only.
     */
    fun outputScaleNeed(): Int = 0

    /**
     * Whether this renderer debands the frame it shows (its screen filter has deband on), for the output cap: while any surface does, the
     * frame's scale may also be capped to one that doesn't divide the internal scale (GPU::OutputCapDeband). Render thread only.
     */
    fun debandsOutput(): Boolean = false

    /**
     * Which DS screens this renderer shows (OVERLAY_SCREEN_TOP / OVERLAY_SCREEN_BOTTOM bits, 0 when none). Render thread only.
     */
    fun shownScreens(): Int = 0

    /**
     * Frees the renderer's GL objects when it won't draw again; called on the render thread with the GL context current.
     */
    fun release()
}