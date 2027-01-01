package me.magnum.melonds.ui.emulator

import android.content.Context
import android.os.Build
import android.util.AttributeSet
import android.util.Log
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import me.magnum.melonds.common.opengl.BottomDraw
import me.magnum.melonds.common.opengl.EffectPrograms
import me.magnum.melonds.common.opengl.SharedPrePassOutput
import me.magnum.melonds.domain.model.EMULATOR_TARGET_FPS
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration
import me.magnum.melonds.ui.emulator.render.EmulatorRenderer
import me.magnum.melonds.ui.emulator.render.GlContext
import me.magnum.melonds.ui.emulator.render.SurfaceRenderer

class EmulatorSurfaceView(context: Context, attrs: AttributeSet? = null) : SurfaceView(context, attrs), SurfaceHolder.Callback {

    private companion object {
        const val TAG = "EmulatorSurfaceView"
        const val PACED_FRAME_RATE = EMULATOR_TARGET_FPS.toFloat()
    }

    private val surfaceLock = Any()
    private var surfaceWidth = 0
    private var surfaceHeight = 0
    private var surface: Surface? = null
    // Surface callbacks so far, so the renderer can tell a vsync with none since its last one; guarded by surfaceLock
    private var surfaceEvents = 0
    private var renderer: EmulatorRenderer? = null
    private var surfaceRenderer: SurfaceRenderer? = null
    // Only accessed from the main thread, like the surface callbacks
    private var isPacedFrameRateEnabled = false
    // Wakes the stopped vsync callback after a surface or size change; set before the surface is presented
    @Volatile
    private var redrawListener: Runnable? = null

    init {
        holder.addCallback(this)
    }

    fun setRenderer(emulatorRenderer: EmulatorRenderer) {
        renderer = emulatorRenderer
    }

    fun updateRendererConfiguration(newRendererConfiguration: RuntimeRendererConfiguration?) {
        renderer?.updateRendererConfiguration(newRendererConfiguration)
    }

    /** Called after each change to what this surface or its renderer draws, so a stopped vsync callback presents again. */
    fun setRedrawListener(listener: Runnable) {
        redrawListener = listener
        renderer?.setRedrawListener(listener)
    }

    /** Gives the renderer the pre-pass output that the surfaces of one present share; call after [setRenderer]. */
    fun setSharedPrePassOutput(shared: SharedPrePassOutput) {
        renderer?.setSharedPrePassOutput(shared)
    }

    /** Gives the renderer the Lua effects' programs, before its first frame; call after [setRenderer]. */
    fun setEffectPrograms(programs: EffectPrograms) {
        renderer?.setEffectPrograms(programs)
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        // The viewport follows the view's size
        redrawListener?.run()
    }

    fun setSurfaceRenderer(newRenderer: SurfaceRenderer, glContext: GlContext) {
        synchronized(surfaceLock) {
            surfaceRenderer?.stop(glContext)
            surfaceRenderer = newRenderer
        }
    }

    /** While enabled, the surface asks for a 60 FPS-compatible refresh rate; main thread only. */
    fun setPacedFrameRateEnabled(enabled: Boolean) {
        if (enabled == isPacedFrameRateEnabled) {
            return
        }

        isPacedFrameRateEnabled = enabled
        holder.surface?.takeIf { it.isValid }?.let {
            applyFrameRate(it)
        }
    }

    override fun surfaceCreated(holder: SurfaceHolder) {
        synchronized(surfaceLock) {
            surface = holder.surface
            surfaceEvents++
        }
        redrawListener?.run()
        // A new surface has no frame rate set
        if (isPacedFrameRateEnabled) {
            applyFrameRate(holder.surface)
        }
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        synchronized(surfaceLock) {
            surfaceWidth = width
            surfaceHeight = height
            surfaceEvents++
        }
        redrawListener?.run()
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        synchronized(surfaceLock) {
            surface = null
            surfaceEvents++
        }
        // The next present destroys the window surface
        redrawListener?.run()
    }

    private fun applyFrameRate(surface: Surface) {
        // 0 clears the frame rate
        val frameRate = if (isPacedFrameRateEnabled) PACED_FRAME_RATE else 0f
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                surface.setFrameRate(frameRate, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE, Surface.CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS)
            } else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                surface.setFrameRate(frameRate, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
            }
        } catch (e: Exception) {
            // Thrown if the surface was released meanwhile; the frame rate is applied again to the next surface
            Log.w(TAG, "Failed to set the surface frame rate", e)
        }
    }

    /** Whether this surface's renderer can draw a frame with screens at 1x; false without a renderer; render thread only. */
    fun canDrawHalvesAt1x(): Boolean {
        return renderer?.canDrawHalvesAt1x() ?: true
    }

    /** How big this surface's renderer shows the screens; 0 without a renderer; render thread only, after [doFrame]. */
    fun outputScaleNeed(): Int {
        return renderer?.outputScaleNeed() ?: 0
    }

    /** Whether this surface's renderer debands what it shows; false without a renderer; render thread only, after [doFrame]. */
    fun debandsOutput(): Boolean {
        return renderer?.debandsOutput() ?: false
    }

    /** Which DS screens this surface's renderer shows, 0 without one; render thread only, after [doFrame]. */
    fun shownScreens(): Int {
        return renderer?.shownScreens() ?: 0
    }

    /** This surface's draw of the bottom screen, null without a renderer; render thread only. */
    val bottomDraw: BottomDraw?
        get() = renderer?.bottomDraw

    /** Draws the frame on this surface and returns whether the draw was skipped, as the surface shows the same already; render thread only. */
    fun doFrame(glContext: GlContext, presentFrameWrapper: PresentFrameWrapper): Boolean {
        synchronized(surfaceLock) {
            return surfaceRenderer?.doFrame(
                glContext = glContext,
                surfaceView = this,
                surface = surface,
                surfaceEvents = surfaceEvents,
                surfaceWidth = surfaceWidth,
                surfaceHeight = surfaceHeight,
                renderer = renderer,
                presentFrameWrapper = presentFrameWrapper,
            ) ?: false
        }
    }

    fun stop(glContext: GlContext) {
        synchronized(surfaceLock) {
            surfaceRenderer?.stop(glContext)
        }
    }

    /** Stops the surface and frees the renderer's GL objects; render thread only. */
    fun releaseRenderer(glContext: GlContext) {
        synchronized(surfaceLock) {
            surfaceRenderer?.stop(glContext)
            try {
                // There may be no window surface left, so use the pbuffer, since GL objects are only freed with a current context
                glContext.useWithoutSurface()
            } catch (e: GlContext.GlContextException) {
                Log.w(TAG, "Failed to make the GL context current to release the renderer", e)
                renderer?.forgetGpuMemory()
                return
            }
            renderer?.release()
        }
    }
}
