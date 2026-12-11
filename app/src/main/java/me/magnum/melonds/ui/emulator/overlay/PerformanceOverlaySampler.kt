package me.magnum.melonds.ui.emulator.overlay

import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.Process
import android.system.Os
import android.system.OsConstants
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.PerformanceMonitor
import me.magnum.melonds.impl.diagnostics.FrameIntervalWindow
import me.magnum.melonds.impl.diagnostics.PerformanceOverlaySources
import java.util.EnumSet
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.roundToInt

/** Samples the overlay's values once a second on its own thread while started, and gives each line to [onLine] on the main thread. */
internal class PerformanceOverlaySampler(
    context: Context,
    gapPx: Int,
    private val fpsProvider: () -> Float,
    private val onLine: (CharSequence) -> Unit,
) {

    companion object {
        private const val SAMPLE_INTERVAL_MS = 1000L
        private const val ONE_PERCENT_LOW_WINDOW_SECONDS = 10
        // Frames kept per second for the 1% low; fast-forward beyond this rate is cut short
        private const val MAX_FRAMES_PER_SECOND = 1024
        // Each sampler owns the native frame capture while it runs, so an older one's late stop can't turn off a newer one's capture
        private val nextCaptureOwner = AtomicLong()
    }

    private val appContext = context.applicationContext
    private val mainHandler = Handler(Looper.getMainLooper())
    private val thread = HandlerThread("PerfOverlay", Process.THREAD_PRIORITY_BACKGROUND).apply { start() }
    private val handler = Handler(thread.looper)
    private val captureOwner = nextCaptureOwner.incrementAndGet()
    // Main thread: bumped by each start and stop, so a line from an earlier run is dropped
    private var generation = 0

    // Sampler thread only from here on
    private val sources by lazy(LazyThreadSafetyMode.NONE) { PerformanceOverlaySources(appContext) }
    private val frameWindow by lazy(LazyThreadSafetyMode.NONE) { FrameIntervalWindow(ONE_PERCENT_LOW_WINDOW_SECONDS, MAX_FRAMES_PER_SECOND) }
    private val line = PerformanceOverlayLine(gapPx)
    private val probedMonitors = EnumSet.noneOf(PerformanceMonitor::class.java)
    private val availableMonitors = EnumSet.of(PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW)
    private var monitors: Set<PerformanceMonitor> = emptySet()
    private var runGeneration = 0
    private var isRunning = false
    private val clockTicksPerSecond = Os.sysconf(OsConstants._SC_CLK_TCK).takeIf { it > 0 } ?: 100L
    private val coreCount = Os.sysconf(OsConstants._SC_NPROCESSORS_CONF).takeIf { it > 0 } ?: Runtime.getRuntime().availableProcessors().toLong()
    private var lastCpuTicks = -1L
    private var lastCpuTicksNs = 0L
    private val sampleRunnable = Runnable { sample() }

    /** Starts sampling [monitors], replacing any run already going. */
    fun start(monitors: Set<PerformanceMonitor>) {
        generation++
        val startGeneration = generation
        val monitorsCopy = monitors.toSet()
        handler.removeCallbacksAndMessages(null)
        handler.post { startOnSamplerThread(monitorsCopy, startGeneration) }
    }

    fun stop() {
        generation++
        handler.removeCallbacksAndMessages(null)
        handler.post { stopOnSamplerThread() }
    }

    /** Stops sampling for good and ends the thread. */
    fun release() {
        stop()
        thread.quitSafely()
    }

    private fun stopOnSamplerThread() {
        isRunning = false
        // A sample() that was running when stop() cleared the queue may have posted itself again
        handler.removeCallbacks(sampleRunnable)
        MelonEmulator.setOverlayFrameCaptureEnabled(false, captureOwner)
    }

    private fun startOnSamplerThread(newMonitors: Set<PerformanceMonitor>, startGeneration: Int) {
        isRunning = true
        monitors = newMonitors
        runGeneration = startGeneration
        newMonitors.filter { probedMonitors.add(it) }.forEach { monitor ->
            val isAvailable = when (monitor) {
                PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW -> true
                PerformanceMonitor.CPU -> sources.probeCpu()
                PerformanceMonitor.GPU -> sources.probeGpu()
                PerformanceMonitor.RAM -> sources.probeRam()
                PerformanceMonitor.GPU_MEMORY -> sources.probeGpuMemory() != null
                PerformanceMonitor.TEMPERATURE -> sources.probeTemperature() != null
            }
            if (isAvailable) availableMonitors.add(monitor)
        }

        val isOnePercentLowShown = PerformanceMonitor.ONE_PERCENT_LOW in newMonitors
        if (isOnePercentLowShown) {
            frameWindow.clear()
        }
        MelonEmulator.setOverlayFrameCaptureEnabled(isOnePercentLowShown, captureOwner)
        lastCpuTicks = if (isShown(PerformanceMonitor.CPU)) sources.readCpuTicks() else -1L
        lastCpuTicksNs = System.nanoTime()
        // Likewise for a restart, which would otherwise sample twice a second
        handler.removeCallbacks(sampleRunnable)
        handler.postDelayed(sampleRunnable, SAMPLE_INTERVAL_MS)
    }

    private fun isShown(monitor: PerformanceMonitor) = monitor in monitors && monitor in availableMonitors

    private fun sample() {
        if (!isRunning) {
            return
        }
        handler.postDelayed(sampleRunnable, SAMPLE_INTERVAL_MS)
        line.clear()
        if (isShown(PerformanceMonitor.FPS)) {
            line.addFps(fpsProvider().roundToInt())
        }
        if (isShown(PerformanceMonitor.ONE_PERCENT_LOW)) {
            frameWindow.addSecond { MelonEmulator.drainOverlayFrameIntervals(it) }
            val onePercentLow = frameWindow.onePercentLowFps()
            if (!onePercentLow.isNaN()) line.addOnePercentLow(onePercentLow.roundToInt())
        }
        if (isShown(PerformanceMonitor.CPU)) {
            sampleCpu()?.let { line.addPercent("CPU", it) }
        }
        if (isShown(PerformanceMonitor.GPU)) {
            sources.readGpuBusyPct()?.let { line.addPercent("GPU", it.roundToInt().coerceIn(0, 100)) }
        }
        if (isShown(PerformanceMonitor.RAM)) {
            sources.readResidentSetKb().takeIf { it >= 0 }?.let { line.addMemory("RAM", it) }
        }
        if (isShown(PerformanceMonitor.GPU_MEMORY)) {
            sources.readGpuMemoryKb().takeIf { it >= 0 }?.let { line.addMemory("VRAM", it) }
        }
        if (isShown(PerformanceMonitor.TEMPERATURE)) {
            sources.readTemperatureC()?.let { line.addTemperature(it.roundToInt()) }
        }

        val text = line.build()
        val lineGeneration = runGeneration
        mainHandler.post {
            if (lineGeneration == generation) {
                onLine(text)
            }
        }
    }

    /** This process's CPU use since the last sample as a share of all cores, or null if unreadable. */
    private fun sampleCpu(): Int? {
        val ticks = sources.readCpuTicks()
        val nowNs = System.nanoTime()
        if (ticks < 0) {
            return null
        }
        // Measured from the last successful read, so a failed read doesn't put two intervals' time over one
        val previousTicks = lastCpuTicks
        val elapsedNs = nowNs - lastCpuTicksNs
        lastCpuTicks = ticks
        lastCpuTicksNs = nowNs
        if (previousTicks < 0 || elapsedNs <= 0) {
            return null
        }
        val cpuSeconds = (ticks - previousTicks).toDouble() / clockTicksPerSecond
        val share = cpuSeconds / (elapsedNs / 1e9 * coreCount)
        return (share * 100).roundToInt().coerceIn(0, 100)
    }
}
