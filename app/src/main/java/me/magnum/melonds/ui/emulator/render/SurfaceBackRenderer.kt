package me.magnum.melonds.ui.emulator.render

import android.opengl.EGLSurface
import android.opengl.GLES30
import android.util.Log
import android.view.Surface
import android.view.SurfaceView
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

class SurfaceBackRenderer : SurfaceRenderer() {

    private companion object {
        const val TAG = "SurfaceBackRenderer"
    }

    private enum class SurfaceState {
        UNINITIALIZED,
        DIRTY,
        READY,
    }

    private var windowSurface: EGLSurface? = null
    private var surfaceState = SurfaceState.UNINITIALIZED
    private var lastWidth = 0
    private var lastHeight = 0
    // The last frame's viewport and swap result, so a repeat is skipped only while the surface shows that draw; render thread only
    private var lastViewportWidth = 0
    private var lastViewportHeight = 0
    private var isLastSwapGood = false
    // EmulatorSurfaceView's surface events at the last call, and whether the window surface has its swap interval yet; render thread only
    private var lastSurfaceEvents = 0
    private var isSwapIntervalSet = false
    // One log line per run of failures, since each vsync tries again
    private var isEglFailureLogged = false

    override fun doFrame(
        glContext: GlContext,
        surfaceView: SurfaceView,
        surface: Surface?,
        surfaceEvents: Int,
        surfaceWidth: Int,
        surfaceHeight: Int,
        renderer: EmulatorRenderer?,
        presentFrameWrapper: PresentFrameWrapper,
    ): Boolean {
        val hasSurfaceEvent = surfaceEvents != lastSurfaceEvents
        lastSurfaceEvents = surfaceEvents
        // A new window surface shows nothing yet
        var mayKeepLastDraw = isLastSwapGood
        if (windowSurface == null) {
            val currentSurface = surface ?: return false
            windowSurface = tryEgl { glContext.createWindowSurface(currentSurface) } ?: return false
            isSwapIntervalSet = false
            mayKeepLastDraw = false
        } else if (surface == null) {
            // Surface was destroyed
            windowSurface?.let {
                glContext.destroyWindowSurface(it)
                windowSurface = null
            }
            return false
        } else if (mayKeepLastDraw && !hasSurfaceEvent && isUnchangedRepeat(surfaceView, surfaceWidth, surfaceHeight, renderer, presentFrameWrapper)) {
            // Skipped before any EGL call, so a repeat costs no context switch; SurfaceFlinger keeps showing the last buffer
            return true
        }

        if (tryEgl { glContext.use(windowSurface!!) } == null) {
            // The window may be gone or the surface broken, so a new one is made on the next vsync
            windowSurface?.let {
                glContext.destroyWindowSurface(it)
                windowSurface = null
            }
            return false
        }
        isEglFailureLogged = false
        if (!isSwapIntervalSet) {
            // Swaps don't wait for vsync, as the vsync callback already paces them
            glContext.disableSwapInterval()
            isSwapIntervalSet = true
        }
        val viewportWidth = surfaceView.width
        val viewportHeight = surfaceView.height
        GLES30.glViewport(0, 0, viewportWidth, viewportHeight)
        if (viewportWidth != lastViewportWidth || viewportHeight != lastViewportHeight) {
            lastViewportWidth = viewportWidth
            lastViewportHeight = viewportHeight
            mayKeepLastDraw = false
        }

        if (surfaceState == SurfaceState.UNINITIALIZED && renderer != null) {
            renderer.onSurfaceCreated()
            surfaceState = SurfaceState.DIRTY
            mayKeepLastDraw = false
        }

        if (surfaceWidth != lastWidth || surfaceHeight != lastHeight) {
            surfaceState = SurfaceState.DIRTY
            lastWidth = surfaceWidth
            lastHeight = surfaceHeight
        }

        if (surfaceState == SurfaceState.DIRTY && renderer != null) {
            renderer.onSurfaceChanged(surfaceWidth, surfaceHeight)
            surfaceState = SurfaceState.READY
            mayKeepLastDraw = false
        }

        val isRepeatSkipped = renderer?.drawFrame(presentFrameWrapper, mayKeepLastDraw) ?: false
        if (isRepeatSkipped) {
            // SurfaceFlinger keeps showing the last buffer
            return true
        }
        isLastSwapGood = glContext.swapBuffers(windowSurface!!)
        return false
    }

    // Whether the surface, its view and the renderer are all as at the last draw, so drawFrame would skip without updating anything
    private fun isUnchangedRepeat(
        surfaceView: SurfaceView,
        surfaceWidth: Int,
        surfaceHeight: Int,
        renderer: EmulatorRenderer?,
        presentFrameWrapper: PresentFrameWrapper,
    ): Boolean {
        return surfaceState == SurfaceState.READY && surfaceWidth == lastWidth && surfaceHeight == lastHeight &&
            surfaceView.width == lastViewportWidth && surfaceView.height == lastViewportHeight && renderer?.isUnchangedRepeat(presentFrameWrapper) == true
    }

    /** [block]'s result, or null if EGL failed, which would otherwise end the render thread and the app. */
    private fun <T : Any> tryEgl(block: () -> T): T? {
        return try {
            block()
        } catch (e: GlContext.GlContextException) {
            if (!isEglFailureLogged) {
                isEglFailureLogged = true
                Log.w(TAG, "EGL failed for the window surface. Trying again on the next vsync", e)
            }
            null
        }
    }

    override fun stop(glContext: GlContext) {
        windowSurface?.let {
            glContext.destroyWindowSurface(it)
            windowSurface = null
        }
        surfaceState = SurfaceState.UNINITIALIZED
        lastWidth = 0
        lastHeight = 0
        isLastSwapGood = false
        isSwapIntervalSet = false
    }
}
