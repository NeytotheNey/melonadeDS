package me.magnum.melonds.ui.emulator.render

import android.os.Build
import android.view.Choreographer
import androidx.annotation.RequiresApi
import me.magnum.melonds.ui.emulator.render.ChoreographerFrameRenderer.Companion.asVsyncPeriodOrZero

@RequiresApi(Build.VERSION_CODES.TIRAMISU)
class ChoreographerVSyncFrameRenderer(
    private val frameRenderCoordinator: FrameRenderCoordinator,
) : ChoreographerFrameRenderer, Choreographer.VsyncCallback {

    override fun startRendering() {
        Choreographer.getInstance().postVsyncCallback(this)
    }

    override fun stopRendering() {
        Choreographer.getInstance().removeVsyncCallback(this)
    }

    override fun resumeRendering() {
        Choreographer.getInstance().postVsyncCallback(this)
    }

    override fun onVsync(data: Choreographer.FrameData) {
        // Asked first, so a present that runs past the next vsync still gets that vsync's callback right after it
        Choreographer.getInstance().postVsyncCallback(this)
        val frameDelta = data.preferredFrameTimeline.deadlineNanos - data.frameTimeNanos
        val frameDeadline = if (frameDelta > ChoreographerFrameRenderer.DEADLINE_FRAME_TIME_THRESHOLD) {
            data.preferredFrameTimeline.deadlineNanos
        } else {
            null
        }

        frameRenderCoordinator.renderFrame(frameDeadline, data.frameTimeNanos, getVsyncPeriodNanos(data))
    }

    /** The system's vsync period for this app, from the spacing of the frame timelines, or 0 if unknown. */
    private fun getVsyncPeriodNanos(data: Choreographer.FrameData): Long {
        // The array is reused by Choreographer, so this doesn't allocate
        val timelines = data.frameTimelines
        if (timelines.size < 2) {
            return 0L
        }
        return (timelines[1].expectedPresentationTimeNanos - timelines[0].expectedPresentationTimeNanos).asVsyncPeriodOrZero()
    }
}
