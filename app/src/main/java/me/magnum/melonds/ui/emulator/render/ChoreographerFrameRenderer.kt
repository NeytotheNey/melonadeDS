package me.magnum.melonds.ui.emulator.render

/** Calls FrameRenderCoordinator.renderFrame on each vsync; started, stopped and called back on the render thread, whose Choreographer it uses. */
interface ChoreographerFrameRenderer {

    companion object {
        /** The frame period threshold from which deadlines apply; shorter periods can drop frames without hurting smoothness. */
        const val DEADLINE_FRAME_TIME_THRESHOLD = 13333333L

        // Measured periods outside of this range (over 250Hz, or under 20Hz) aren't reported as the vsync period
        val VSYNC_PERIOD_RANGE_NS = 4_000_000L..50_000_000L

        /** This measured period if it's a plausible vsync period, or 0 when it can't be reported as one. */
        fun Long.asVsyncPeriodOrZero(): Long = takeIf { it in VSYNC_PERIOD_RANGE_NS } ?: 0L
    }

    fun startRendering()
    fun stopRendering()
    /** Starts again after [stopRendering] on the same display, keeping what was measured of it. */
    fun resumeRendering()
}