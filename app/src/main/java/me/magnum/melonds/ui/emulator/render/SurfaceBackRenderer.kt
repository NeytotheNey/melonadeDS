package me.magnum.melonds.ui.emulator.render

import android.opengl.EGLSurface
import android.opengl.GLES30
import android.view.Surface
import android.view.SurfaceView
import me.magnum.melonds.domain.model.render.PresentFrameWrapper

class SurfaceBackRenderer : SurfaceRenderer() {

    private enum class SurfaceState {
        UNINITIALIZED,
        DIRTY,
        READY,
    }

    private var windowSurface: EGLSurface? = null
    private var surfaceState = SurfaceState.UNINITIALIZED
    private var lastWidth = 0
    private var lastHeight = 0
    // The viewport of the last frame and whether its swap worked, so a repeat is only skipped while the surface shows that draw as it would be
    // drawn now (debug.melonade.skiprepeat); render thread only, under EmulatorSurfaceView's surfaceLock
    private var lastViewportWidth = 0
    private var lastViewportHeight = 0
    private var isLastSwapGood = false

    override fun doFrame(
        glContext: GlContext,
        surfaceView: SurfaceView,
        surface: Surface?,
        surfaceWidth: Int,
        surfaceHeight: Int,
        renderer: EmulatorRenderer?,
        presentFrameWrapper: PresentFrameWrapper,
    ): Boolean {
        // A new window surface shows nothing yet
        var mayKeepLastDraw = isLastSwapGood
        if (windowSurface == null) {
            val currentSurface = surface ?: return false
            windowSurface = glContext.createWindowSurface(currentSurface)
            mayKeepLastDraw = false
        } else if (surface == null) {
            // Surface was destroyed
            windowSurface?.let {
                glContext.destroyWindowSurface(it)
                windowSurface = null
            }
            return false
        }

        glContext.use(windowSurface!!)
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

    override fun stop(glContext: GlContext) {
        windowSurface?.let {
            glContext.destroyWindowSurface(it)
            windowSurface = null
        }
        surfaceState = SurfaceState.UNINITIALIZED
        lastWidth = 0
        lastHeight = 0
        isLastSwapGood = false
    }
}
