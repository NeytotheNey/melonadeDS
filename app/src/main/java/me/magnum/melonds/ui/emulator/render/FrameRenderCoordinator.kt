package me.magnum.melonds.ui.emulator.render

import android.os.Handler
import android.os.HandlerThread
import android.os.Message
import me.magnum.melonds.MelonDSAndroidInterface
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DisplayPerformanceCapture
import me.magnum.melonds.impl.diagnostics.LogTags
import me.magnum.melonds.ui.emulator.EmulatorSurfaceView
import me.magnum.melonds.ui.emulator.camera.WideCameraController

class FrameRenderCoordinator {

    private val glContext: GlContext

    private val frameRenderThread = FrameRenderThread()
    // Started, stopped and called back on the render thread's looper, which then has its own Choreographer
    private val vsyncRenderer: ChoreographerFrameRenderer
    private val renderHandler: Handler
    private val presentFrameWrapper = PresentFrameWrapper()
    private val surfacesLock = Any()
    private val managedSurfaces = mutableListOf<EmulatorSurfaceView>()
    private val surfacesPendingRemoval = mutableListOf<EmulatorSurfaceView>()
    // Surfaces whose renderer may still own GL objects, which are shared with the emulator's context and so outlive the render context
    private val surfacesToRelease = mutableSetOf<EmulatorSurfaceView>()
    private val surfacesPendingRelease = mutableListOf<EmulatorSurfaceView>()
    // Only accessed from the main thread
    private var framePacingEnabled = false
    private var fastForwardActive = false
    // Whether the surfaces currently ask for 60 FPS
    private var surfaceFrameRateVote = false
    // The WideMelon camera, moved on the render thread for each presented frame (PresentFrameWrapper.wideWindow)
    @Volatile
    var wideCameraController: WideCameraController? = null

    init {
        glContext = GlContext(MelonDSAndroidInterface.getEmulatorGlContext())
        frameRenderThread.start()
        vsyncRenderer = ChoreographerFrameRendererFactory.createFrameRenderer(this)
        // getLooper() waits until the thread has prepared it
        renderHandler = Handler(frameRenderThread.looper) { message ->
            frameRenderThread.handleMessage(message)
            true
        }
    }

    /** Starts presenting a frame on each vsync; any thread. */
    fun startRendering() {
        renderHandler.sendEmptyMessage(MSG_START_RENDERING)
    }

    /** Stops presenting until [startRendering]; any thread. */
    fun stopRendering() {
        renderHandler.sendEmptyMessage(MSG_STOP_RENDERING)
    }

    fun addSurface(surface: EmulatorSurfaceView) {
        surface.setPacedFrameRateEnabled(surfaceFrameRateVote)
        synchronized(surfacesLock) {
            surface.setSurfaceRenderer(SurfaceBackRenderer(), glContext)
            managedSurfaces.add(surface)
            surfacesToRelease.add(surface)
        }
    }

    /** [releaseRenderer]: Also free the surface renderer's GL objects, for surfaces that won't be added again. */
    fun removeSurface(surface: EmulatorSurfaceView, releaseRenderer: Boolean = false) {
        synchronized(surfacesLock) {
            val wasManaged = managedSurfaces.remove(surface)
            if (wasManaged) {
                surfacesPendingRemoval.add(surface)
            }
            val mustRelease = releaseRenderer && surfacesToRelease.remove(surface)
            if (mustRelease) {
                surfacesPendingRelease.add(surface)
            }
            if (wasManaged || mustRelease) {
                frameRenderThread.requestSurfaceDestruction()
            }
        }
    }

    /** Called from the Choreographer callback (render thread) on every vsync with its timestamp and period (0 if unknown). */
    fun renderFrame(frameDeadlineNanos: Long?, vsyncTimeNanos: Long, vsyncPeriodNanos: Long) {
        // The only writer of the vsync tracker, so it keeps one thread
        MelonEmulator.onDisplayVsync(vsyncTimeNanos)
        frameRenderThread.renderFrame(frameDeadlineNanos ?: 0L, vsyncTimeNanos, vsyncPeriodNanos)
    }

    /** Asks the system for a 60 FPS-compatible refresh rate while frame pacing is on; main thread only. */
    fun setFramePacingEnabled(enabled: Boolean) {
        framePacingEnabled = enabled
        updateSurfaceFrameRateVote()
    }

    /** Drops the 60 FPS rate vote while fast-forward is active, since it is not paced; main thread only. */
    fun setFastForwardActive(active: Boolean) {
        fastForwardActive = active
        updateSurfaceFrameRateVote()
    }

    private fun updateSurfaceFrameRateVote() {
        val vote = framePacingEnabled && !fastForwardActive
        if (vote == surfaceFrameRateVote) {
            return
        }

        surfaceFrameRateVote = vote
        val surfaces = synchronized(surfacesLock) { managedSurfaces.toList() }
        surfaces.forEach {
            it.setPacedFrameRateEnabled(vote)
        }
    }

    fun stop() {
        frameRenderThread.requestStop()
        frameRenderThread.quitSafely()
        frameRenderThread.join()
    }

    private inner class FrameRenderThread : HandlerThread("FrameRenderThread") {

        @Volatile private var running = true
        private val renderStatistics = RenderStatistics()

        // Vsync period of the frame being rendered, for the display samples
        private var renderingVsyncPeriodNanos = 0L
        // Last need passed to setOutputScaleNeed(); -1 so the first frame passes its own
        private var lastOutputScaleNeed = -1
        // Whether any surface debanded last frame, as last passed to setOutputDeband(); null so the first frame passes its own
        private var lastOutputDeband: Boolean? = null
        // Bitmask of shown DS screens last passed to MelonEmulator.setShownScreens(); -1 so the first frame sends its own
        private var lastShownScreens = -1
        // Each managed surface's output scale need now and as last logged, so a change logs a line without allocating every frame
        private var surfaceOutputScaleNeeds = IntArray(4)
        private var loggedSurfaceOutputScaleNeeds = IntArray(0)

        private val frameRenderCallback = object : FrameRenderCallback {
            override fun renderFrame(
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
            ): Int {
                val renderStart = System.nanoTime()

                presentFrameWrapper.apply {
                    this.isValidFrame = isValidFrame
                    this.textureId = frameTextureId
                    this.textureWidth = frameTextureWidth
                    this.textureHeight = frameTextureHeight
                    this.topScreenWidth = topScreenWidth
                    this.topScreenMargin = topScreenMargin
                    this.oneScreenHeight = oneScreenHeight
                    // A new one only when it changed, as this runs every frame
                    val guard = this.topScreenGuard
                    if (guard.left != topScreenGuardLeft || guard.right != topScreenGuardRight || guard.top != topScreenGuardTop ||
                        guard.bottom != topScreenGuardBottom) {
                        this.topScreenGuard = FrameGuard(topScreenGuardLeft, topScreenGuardRight, topScreenGuardTop, topScreenGuardBottom)
                    }
                    this.overlayTextureId = overlayTextureId
                    this.overlayScreens = overlayScreens
                    this.halvesAt1x = halvesAt1x
                    this.drawnHalves = drawnHalves
                    this.scaleAt1x = scaleAt1x
                    this.halfScaleAt1x = halfScaleAt1x
                    this.depthTextureId = depthTextureId
                    // depthCamera itself was just filled by presentFrame()
                    this.isDepthCameraValid = isDepthCameraValid
                    this.depthFocus = depthFocus
                    this.frameSequence = frameSequence
                    // Moved once per presented frame, here, so every surface shows the same window; a one-screen frame has no WideMelon camera
                    this.wideWindow = if (isValidFrame && !isOneScreen) {
                        wideCameraController?.onFrame(renderStart, topScreenWidth, topScreenMargin, topWingLines, this.topScreenGuard)
                    } else {
                        null
                    }
                }

                // The emulator draws screens at 1x only while every surface can show them; the output cap uses the biggest scale shown
                var canDrawHalvesAt1x = true
                var outputScaleNeed = 0
                var outputDeband = false
                var shownScreens = 0
                if (surfaceOutputScaleNeeds.size < managedSurfaces.size) {
                    surfaceOutputScaleNeeds = IntArray(managedSurfaces.size)
                }
                var skippedSurfaces = 0
                managedSurfaces.forEachIndexed { index, surface ->
                    if (surface.doFrame(glContext, presentFrameWrapper)) {
                        skippedSurfaces++
                    }
                    canDrawHalvesAt1x = canDrawHalvesAt1x && surface.canDrawHalvesAt1x()
                    val surfaceNeed = surface.outputScaleNeed()
                    surfaceOutputScaleNeeds[index] = surfaceNeed
                    outputScaleNeed = maxOf(outputScaleNeed, surfaceNeed)
                    outputDeband = outputDeband || surface.debandsOutput()
                    shownScreens = shownScreens or surface.shownScreens()
                }
                logSurfaceOutputScaleNeeds(managedSurfaces.size, outputScaleNeed)
                if (outputScaleNeed != lastOutputScaleNeed) {
                    lastOutputScaleNeed = outputScaleNeed
                    MelonEmulator.setOutputScaleNeed(outputScaleNeed)
                }
                // Every surface shows the same frame, so any one debanding lets the cap take a non-dividing scale
                if (outputDeband != lastOutputDeband) {
                    DebugLog.info(LogTags.DEBUG, "OUTCAP: frontend sends deband $outputDeband (was $lastOutputDeband)")
                    lastOutputDeband = outputDeband
                    MelonEmulator.setOutputDeband(outputDeband)
                }
                if (isValidFrame) {
                    val reportedShownScreens = if (shownScreens != 0) shownScreens else (OVERLAY_SCREEN_TOP or OVERLAY_SCREEN_BOTTOM)
                    if (reportedShownScreens != lastShownScreens) {
                        lastShownScreens = reportedShownScreens
                        MelonEmulator.setShownScreens(reportedShownScreens)
                    }
                } else {
                    lastShownScreens = -1
                }

                val renderDuration = System.nanoTime() - renderStart
                val isEverySurfaceSkipped = skippedSurfaces == managedSurfaces.size
                // A render where every surface skipped its repeat stays out of the mean that sets the presentFrame() wait
                if (skippedSurfaces == 0 || !isEverySurfaceSkipped) {
                    renderStatistics.trackRenderEvent(renderDuration)
                }

                if (DisplayPerformanceCapture.isEnabled) {
                    val stateFlags = MelonEmulator.getPerformanceEmulationStateFlags()
                    DisplayPerformanceCapture.record(
                        timestampNs = renderStart,
                        renderDurationNs = renderDuration,
                        isValidFrame = isValidFrame,
                        frameSequence = frameSequence,
                        isEmulationPaused = (stateFlags and MelonEmulator.PERF_STATE_FLAG_PAUSED) != 0,
                        isDsSleeping = (stateFlags and MelonEmulator.PERF_STATE_FLAG_DS_SLEEP) != 0,
                        isFastForward = (stateFlags and MelonEmulator.PERF_STATE_FLAG_FAST_FORWARD) != 0,
                        refreshPeriodNs = renderingVsyncPeriodNanos,
                    )
                }

                return (if (canDrawHalvesAt1x) FrameRenderCallback.RESULT_HALVES_AT_1X else 0) or
                    (if (isEverySurfaceSkipped) FrameRenderCallback.RESULT_ALL_SKIPPED else 0)
            }
        }

        /** Logs the [count] surfaces' needs and the [sent] max when any changed since the last line. */
        private fun logSurfaceOutputScaleNeeds(count: Int, sent: Int) {
            val logged = loggedSurfaceOutputScaleNeeds
            var changed = logged.size != count
            var index = 0
            while (!changed && index < count) {
                changed = logged[index] != surfaceOutputScaleNeeds[index]
                index++
            }
            if (!changed) {
                return
            }

            loggedSurfaceOutputScaleNeeds = surfaceOutputScaleNeeds.copyOf(count)
            DebugLog.info(LogTags.DEBUG, "OUTCAP: frontend sends need $sent, max over $count surfaces: ${loggedSurfaceOutputScaleNeeds.joinToString()}")
        }

        // Render thread
        fun handleMessage(msg: Message) {
            when (msg.what) {
                MSG_START_RENDERING -> if (running) vsyncRenderer.startRendering()
                MSG_STOP_RENDERING -> vsyncRenderer.stopRendering()
                MSG_DESTROY_SURFACES -> destroySurfaces()
                MSG_STOP -> stopThread()
            }
        }

        fun requestSurfaceDestruction() {
            renderHandler.removeMessages(MSG_DESTROY_SURFACES)
            renderHandler.sendEmptyMessage(MSG_DESTROY_SURFACES)
        }

        fun requestStop() {
            running = false
            renderHandler.sendEmptyMessage(MSG_STOP)
        }

        // Render thread, from the vsync callback
        fun renderFrame(frameDeadlineNanos: Long, vsyncTimeNanos: Long, vsyncPeriodNanos: Long) {
            if (!running)
                return

            renderingVsyncPeriodNanos = vsyncPeriodNanos
            synchronized(surfacesLock) {
                val deadline = if (frameDeadlineNanos > 0) {
                    // Use 2x the average render time: only CPU time is measured, so the GPU work needs a large margin
                    frameDeadlineNanos - (renderStatistics.getMeanRenderDurationNs() * 2f).toLong()
                } else {
                    0L
                }
                MelonEmulator.presentFrame(deadline, vsyncTimeNanos, presentFrameWrapper.depthCamera, frameRenderCallback)
            }
        }

        private fun destroySurfaces() {
            synchronized(surfacesLock) {
                surfacesPendingRemoval.forEach {
                    it.stop(glContext)
                }
                surfacesPendingRemoval.clear()
                surfacesPendingRelease.forEach {
                    it.releaseRenderer(glContext)
                }
                surfacesPendingRelease.clear()
            }
        }

        private fun stopThread() {
            vsyncRenderer.stopRendering()
            synchronized(surfacesLock) {
                managedSurfaces.forEach {
                    it.stop(glContext)
                }
                surfacesPendingRemoval.forEach {
                    it.stop(glContext)
                }
                // The renderers are torn down for good, so free their GL objects while the render context still exists
                (surfacesToRelease + surfacesPendingRelease).forEach {
                    it.releaseRenderer(glContext)
                }
                managedSurfaces.clear()
                surfacesPendingRemoval.clear()
                surfacesToRelease.clear()
                surfacesPendingRelease.clear()
            }

            glContext.release()
            glContext.destroy()
        }
    }

    private class RenderStatistics {
        private var meanRenderDurationNs = 0L
        private var collectedSamples = 0

        fun trackRenderEvent(durationNs: Long) {
            if (collectedSamples < 60) {
                collectedSamples++
            }

            meanRenderDurationNs = (meanRenderDurationNs * (collectedSamples - 1) + durationNs) / collectedSamples
        }

        fun getMeanRenderDurationNs(): Long {
            return meanRenderDurationNs
        }
    }

    private companion object {
        const val MSG_START_RENDERING = 1
        const val MSG_STOP_RENDERING = 2
        const val MSG_DESTROY_SURFACES = 3
        const val MSG_STOP = 4
    }
}