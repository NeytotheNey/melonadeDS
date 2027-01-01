package me.magnum.melonds.ui.emulator.render

import android.os.Handler
import android.os.HandlerThread
import android.os.Message
import android.util.Log
import me.magnum.melonds.MelonDSAndroidInterface
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.common.opengl.EffectPrograms
import me.magnum.melonds.common.opengl.SharedPrePassOutput
import me.magnum.melonds.domain.model.render.FrameGuard
import me.magnum.melonds.domain.model.render.FrameRenderCallback
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_BOTTOM
import me.magnum.melonds.domain.model.render.OVERLAY_SCREEN_TOP
import me.magnum.melonds.domain.model.render.PresentFrameWrapper
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DisplayPerformanceCapture
import me.magnum.melonds.impl.diagnostics.LogTags
import me.magnum.melonds.ui.emulator.EmulatorSurfaceView
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference

class FrameRenderCoordinator {

    private val glContext: GlContext
    // Written last by the render thread, read by the main thread after it has joined it
    private var isContextReusable = false

    private val frameRenderThread = FrameRenderThread()
    // Started, stopped and called back on the render thread's looper, which then has its own Choreographer
    private val vsyncRenderer: ChoreographerFrameRenderer
    private val renderHandler: Handler
    private val presentFrameWrapper = PresentFrameWrapper()
    // A surface's pre-pass output for the present being drawn, which a later surface with the same filter and inputs draws; render thread only
    private val sharedPrePassOutput = SharedPrePassOutput()
    // Used by every surface's renderer and deleted after them; render thread only
    private val effectPrograms = EffectPrograms(EffectBuildThread::start)
    private val surfacesLock = Any()
    private val managedSurfaces = mutableListOf<EmulatorSurfaceView>()
    private val surfacesPendingRemoval = mutableListOf<EmulatorSurfaceView>()
    // Surfaces whose renderer may still own GL objects, which stay for the life of the process unless freed here, as the render context is kept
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
    // Written by the main thread, read by the render thread after each present
    @Volatile
    private var isPausedByOverlay = false
    // Whether a MSG_REDRAW is queued, so a change made many times a frame queues one message
    private val isRedrawQueued = AtomicBoolean(false)
    private val redrawRequester = Runnable { requestRedraw() }
    // Set by the main thread, taken once by the render thread
    private val firstFrameListener = AtomicReference<Runnable?>(null)

    init {
        glContext = idleContexts.removeFirstOrNull() ?: GlContext(MelonDSAndroidInterface.getEmulatorGlContext())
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

    /** While a menu or dialog keeps the game paused, the vsync callback stops once nothing on screen can change; main thread. */
    fun setPausedByOverlay(paused: Boolean) {
        isPausedByOverlay = paused
        if (!paused) {
            requestRedraw()
        }
    }

    /** Presents again if the vsync callback stopped while paused, as something a surface draws changed; any thread, after the change. */
    fun requestRedraw() {
        if (isRedrawQueued.compareAndSet(false, true)) {
            renderHandler.sendEmptyMessage(MSG_REDRAW)
        }
    }

    /** Calls [listener] once, on the render thread, after the next emulated frame is drawn; null drops one that still waits. */
    fun setFirstFrameListener(listener: Runnable?) {
        firstFrameListener.set(listener)
    }

    fun addSurface(surface: EmulatorSurfaceView) {
        surface.setPacedFrameRateEnabled(surfaceFrameRateVote)
        synchronized(surfacesLock) {
            surface.setSurfaceRenderer(SurfaceBackRenderer(), glContext)
            surface.setRedrawListener(redrawRequester)
            surface.setSharedPrePassOutput(sharedPrePassOutput)
            surface.setEffectPrograms(effectPrograms)
            managedSurfaces.add(surface)
            surfacesToRelease.add(surface)
        }
        requestRedraw()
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

    /** Main thread; waits until the render thread has let go of the surfaces and the context. */
    fun stop() {
        frameRenderThread.requestStop()
        frameRenderThread.quitSafely()
        frameRenderThread.join()
        if (isContextReusable) {
            idleContexts.add(glContext)
        }
    }

    private inner class FrameRenderThread : HandlerThread("FrameRenderThread") {

        @Volatile private var running = true
        private val renderStatistics = RenderStatistics()
        // Render thread only: whether the vsync callback should run, and whether it stopped while paused with frame idleFrameSequence shown
        private var isRenderingStarted = false
        private var isIdle = false
        private var idleFrameSequence = 0L
        private var isLastRenderEverySurfaceSkipped = false
        // The window config line waits for the first frame, when the game's debug switches (logaserror) are read
        private var isWindowConfigLogged = false

        // Vsync period of the frame being rendered, for the display samples
        private var renderingVsyncPeriodNanos = 0L
        // Last need passed to setOutputScaleNeed(); -1 so the first frame passes its own
        private var lastOutputScaleNeed = -1
        // Whether any surface debanded last frame, as last passed to setOutputDeband(); null so the first frame passes its own
        private var lastOutputDeband: Boolean? = null
        // The presented frame's guard band, and how far off center it was drawn for a DS game's camera
        private var frameGuard = FrameGuard.NONE
        private var frameOffCenterX = 0
        private var frameOffCenterY = 0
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
                viewOffsetX: Int,
                viewOffsetY: Int,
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
                isDepthPending: Boolean,
                isDepthCameraValid: Boolean,
                depthFocus: Float,
                frameSequence: Long,
                topPictureId: Long,
                bottomPictureId: Long,
            ): Int {
                val renderStart = System.nanoTime()
                if (!isWindowConfigLogged && isValidFrame) {
                    isWindowConfigLogged = true
                    DebugLog.info(LogTags.DEBUG, glContext.windowConfigDescription)
                }

                presentFrameWrapper.apply {
                    this.isValidFrame = isValidFrame
                    this.textureId = frameTextureId
                    this.textureWidth = frameTextureWidth
                    this.textureHeight = frameTextureHeight
                    this.topScreenWidth = topScreenWidth
                    this.topScreenMargin = topScreenMargin
                    this.oneScreenHeight = oneScreenHeight
                    // New ones only when they changed, as this runs every frame
                    val guard = frameGuard
                    val hasGuardChanged = guard.left != topScreenGuardLeft || guard.right != topScreenGuardRight || guard.top != topScreenGuardTop ||
                        guard.bottom != topScreenGuardBottom
                    if (hasGuardChanged) {
                        frameGuard = FrameGuard(topScreenGuardLeft, topScreenGuardRight, topScreenGuardTop, topScreenGuardBottom)
                    }
                    // A GBA game has no second screen or effect that goes by its middle
                    val offCenterX = if (oneScreenHeight > 0) 0 else viewOffsetX
                    val offCenterY = if (oneScreenHeight > 0) 0 else viewOffsetY
                    if (hasGuardChanged || offCenterX != frameOffCenterX || offCenterY != frameOffCenterY) {
                        frameOffCenterX = offCenterX
                        frameOffCenterY = offCenterY
                        this.nativeGuard = frameGuard.centering(offCenterX, offCenterY)
                    }
                    this.overlayTextureId = overlayTextureId
                    this.overlayScreens = overlayScreens
                    this.halvesAt1x = halvesAt1x
                    this.drawnHalves = drawnHalves
                    this.scaleAt1x = scaleAt1x
                    this.halfScaleAt1x = halfScaleAt1x
                    this.depthTextureId = depthTextureId
                    this.isDepthPending = isDepthPending
                    // depthCamera itself was just filled by presentFrame()
                    this.isDepthCameraValid = isDepthCameraValid
                    this.depthFocus = depthFocus
                    this.frameSequence = frameSequence
                    this.topPictureId = topPictureId
                    this.bottomPictureId = bottomPictureId
                    // Moved once per presented frame, here, so every surface shows the same window
                    this.wideWindow = if (isValidFrame) {
                        wideCameraController?.onFrame(renderStart, topScreenWidth, topScreenMargin, topWingLines, frameGuard, viewOffsetX, viewOffsetY)
                    } else {
                        null
                    }
                    // Without a camera's window a frame drawn off center shows its centered part
                    this.topScreenGuard = if (this.wideWindow != null) frameGuard else this.nativeGuard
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
                sharedPrePassOutput.clear()
                managedSurfaces.forEach { surface -> surface.bottomDraw?.let { sharedPrePassOutput.bottomDraws.add(it) } }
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
                if (isValidFrame && firstFrameListener.get() != null) {
                    firstFrameListener.getAndSet(null)?.run()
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
                isLastRenderEverySurfaceSkipped = isEverySurfaceSkipped
                // Only a render where every surface drew counts for the mean that sets the presentFrame() wait, as the next one can be such a render
                if (skippedSurfaces == 0) {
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
                MSG_START_RENDERING -> if (running && !isRenderingStarted) {
                    isRenderingStarted = true
                    vsyncRenderer.startRendering()
                }
                MSG_STOP_RENDERING -> {
                    isRenderingStarted = false
                    leaveIdle()
                    vsyncRenderer.stopRendering()
                }
                MSG_REDRAW -> {
                    // Cleared first, so a change made from here on queues another message
                    isRedrawQueued.set(false)
                    resumeFromIdle()
                }
                MSG_CHECK_IDLE -> if (isIdle) {
                    // A resume while a menu stays open, or a frame pushed meanwhile, which nothing else reports
                    if (isPausedByOverlay && MelonEmulator.isPresentIdle(idleFrameSequence)) {
                        renderHandler.sendEmptyMessageDelayed(MSG_CHECK_IDLE, IDLE_CHECK_INTERVAL_MS)
                    } else {
                        resumeFromIdle()
                    }
                }
                MSG_DESTROY_SURFACES -> destroySurfaces()
                MSG_STOP -> stopThread()
            }
        }

        // Render thread, from the vsync callback after a present: stops the callback when nothing on screen can change until a wake
        private fun stopIfIdle() {
            // The WideMelon camera's timers can move its window on any present, so it keeps the callback running
            if (!isPausedByOverlay || !isLastRenderEverySurfaceSkipped || !presentFrameWrapper.isValidFrame || presentFrameWrapper.wideWindow != null) {
                return
            }
            val sequence = presentFrameWrapper.frameSequence
            if (!MelonEmulator.isPresentIdle(sequence)) {
                return
            }
            isIdle = true
            idleFrameSequence = sequence
            vsyncRenderer.stopRendering()
            renderHandler.sendEmptyMessageDelayed(MSG_CHECK_IDLE, IDLE_CHECK_INTERVAL_MS)
            DebugLog.info(LogTags.DEBUG, "PRESENTIDLE: vsync callback stopped at frame $sequence")
        }

        private fun resumeFromIdle() {
            if (!isIdle) {
                return
            }
            leaveIdle()
            if (isRenderingStarted && running) {
                vsyncRenderer.resumeRendering()
                DebugLog.info(LogTags.DEBUG, "PRESENTIDLE: vsync callback resumed")
            }
        }

        private fun leaveIdle() {
            isIdle = false
            renderHandler.removeMessages(MSG_CHECK_IDLE)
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
            stopIfIdle()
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
            isRenderingStarted = false
            leaveIdle()
            vsyncRenderer.stopRendering()
            synchronized(surfacesLock) {
                managedSurfaces.forEach {
                    it.stop(glContext)
                }
                surfacesPendingRemoval.forEach {
                    it.stop(glContext)
                }
                // The renderers are torn down for good, so free their GL objects: the context is kept, and what is not freed here stays for the life of the process
                (surfacesToRelease + surfacesPendingRelease).forEach {
                    it.releaseRenderer(glContext)
                }
                managedSurfaces.clear()
                surfacesPendingRemoval.clear()
                surfacesToRelease.clear()
                surfacesPendingRelease.clear()
            }

            try {
                glContext.useWithoutSurface()
            } catch (e: GlContext.GlContextException) {
                Log.w(TAG, "Failed to make the GL context current to delete the effects' programs", e)
            }
            effectPrograms.delete()
            isContextReusable = glContext.release()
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
        const val TAG = "FrameRenderCoordinator"
        // Stopped coordinators' contexts for the next ones, never destroyed (code-notes.md, "Frame presentation"); main thread only
        val idleContexts = ArrayDeque<GlContext>()

        const val MSG_START_RENDERING = 1
        const val MSG_STOP_RENDERING = 2
        const val MSG_DESTROY_SURFACES = 3
        const val MSG_STOP = 4
        const val MSG_REDRAW = 5
        const val MSG_CHECK_IDLE = 6
        // How often a stopped vsync callback checks that the emulator thread is still parked with no new frame
        const val IDLE_CHECK_INTERVAL_MS = 500L
    }
}