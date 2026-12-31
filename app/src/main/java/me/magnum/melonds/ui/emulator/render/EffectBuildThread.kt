package me.magnum.melonds.ui.emulator.render

import android.os.Process
import me.magnum.melonds.MelonDSAndroidInterface
import me.magnum.melonds.common.opengl.BackgroundBuild
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LogTags
import java.util.concurrent.Executors

/** The thread that builds the Lua effects' programs, with a GL context that shares with every present context; both stay for the life of the process, as those do. */
internal object EffectBuildThread {

    // As BUILD_THREAD_NICE in ThreadPlacement.cpp, so it's below the frame thread and the render threads
    private const val PRIORITY = 4

    // Started by the first build
    private val executor = Executors.newSingleThreadExecutor { worker ->
        Thread({
            Process.setThreadPriority(PRIORITY)
            worker.run()
        }, "EffectBuildThread")
    }
    // Current on the thread since it was made; that thread only
    private var context: GlContext? = null
    // That thread only
    private var hasContextFailed = false

    /** Runs [build] after the ones handed over before it, or refuses it without a GL context; any thread. */
    fun start(build: BackgroundBuild<*>) {
        executor.execute {
            if (hasContext()) {
                build.run()
            } else {
                build.refuse()
            }
        }
    }

    private fun hasContext(): Boolean {
        if (context == null && !hasContextFailed) {
            try {
                context = GlContext(MelonDSAndroidInterface.getEmulatorGlContext()).also { it.useWithoutSurface() }
            } catch (e: GlContext.GlContextException) {
                hasContextFailed = true
                DebugLog.warn(LogTags.DEBUG, "EFFECTBUILD: no GL context for the thread, so the render thread builds the effects' programs", e)
            }
        }
        return context != null
    }
}
