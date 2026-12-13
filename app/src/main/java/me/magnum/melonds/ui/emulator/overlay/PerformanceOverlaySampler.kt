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

/** Samples the overlay's values once a second on its own thread while started, and gives each text and the graph's frame times (ms, or null) to [onSample] on the main thread. */
internal class PerformanceOverlaySampler(
    context: Context,
    gapPx: Int,
    private val fpsProvider: () -> Float,
    private val onSample: (CharSequence, FloatArray?) -> Unit,
) {

    /** What a run samples and how its text is laid out; [isFull] adds the clocks, a temperature per unit and the system's memory. */
    data class Config(val monitors: Set<PerformanceMonitor>, val isFull: Boolean, val isStacked: Boolean) {
        val isFrameTimeGraphShown get() = isFull && isStacked && PerformanceMonitor.FRAME_TIME_GRAPH in monitors
    }

    companion object {
        private const val SAMPLE_INTERVAL_MS = 1000L
        private const val ONE_PERCENT_LOW_WINDOW_SECONDS = 10
        // Frames kept per second for the 1% low; fast-forward beyond this rate is cut short
        private const val MAX_FRAMES_PER_SECOND = 1024
        // About 4 seconds at the DS's rate
        const val GRAPH_FRAMES = 240
        // Each sampler owns the native frame capture while it runs, so an older one's late stop can't turn off a newer one's capture
        private val nextCaptureOwner = AtomicLong()
    }

    private val appContext = context.applicationContext
    private val mainHandler = Handler(Looper.getMainLooper())
    private val thread = HandlerThread("PerfOverlay", Process.THREAD_PRIORITY_BACKGROUND).apply { start() }
    private val handler = Handler(thread.looper)
    private val captureOwner = nextCaptureOwner.incrementAndGet()
    // Main thread: bumped by each start and stop, so a sample from an earlier run is dropped
    private var generation = 0

    // Sampler thread only from here on
    private val sources by lazy(LazyThreadSafetyMode.NONE) { PerformanceOverlaySources(appContext) }
    private val frameWindow by lazy(LazyThreadSafetyMode.NONE) { FrameIntervalWindow(ONE_PERCENT_LOW_WINDOW_SECONDS, MAX_FRAMES_PER_SECOND) }
    private val text = PerformanceOverlayText(gapPx)
    private val probedMonitors = EnumSet.noneOf(PerformanceMonitor::class.java)
    private val availableMonitors = EnumSet.of(PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW)
    private val graphFrameTimesMs = FloatArray(GRAPH_FRAMES)
    private var config = Config(emptySet(), isFull = false, isStacked = false)
    private var areClocksProbed = false
    private var runGeneration = 0
    private var isRunning = false
    private val clockTicksPerSecond = Os.sysconf(OsConstants._SC_CLK_TCK).takeIf { it > 0 } ?: 100L
    private val coreCount = Os.sysconf(OsConstants._SC_NPROCESSORS_CONF).takeIf { it > 0 } ?: Runtime.getRuntime().availableProcessors().toLong()
    private var lastCpuTicks = -1L
    private var lastCpuTicksNs = 0L
    private val sampleRunnable = Runnable { sample() }

    /** Starts sampling for [config], replacing any run already going. */
    fun start(config: Config) {
        generation++
        val startGeneration = generation
        val configCopy = config.copy(monitors = config.monitors.toSet())
        handler.removeCallbacksAndMessages(null)
        handler.post { startOnSamplerThread(configCopy, startGeneration) }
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

    private fun startOnSamplerThread(newConfig: Config, startGeneration: Int) {
        isRunning = true
        config = newConfig
        runGeneration = startGeneration
        val newMonitors = newConfig.monitors
        newMonitors.filter { probedMonitors.add(it) }.forEach { monitor ->
            val isAvailable = when (monitor) {
                PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW, PerformanceMonitor.GPU_MEMORY, PerformanceMonitor.FRAME_TIME_GRAPH -> true
                PerformanceMonitor.CPU -> sources.probeCpu()
                PerformanceMonitor.GPU -> sources.probeGpu()
                PerformanceMonitor.RAM -> sources.probeRam()
                PerformanceMonitor.TEMPERATURE -> sources.probeTemperature() != null
            }
            if (isAvailable) availableMonitors.add(monitor)
        }
        if (newConfig.isFull && !areClocksProbed) {
            // A clock that can't be read is left out of its item
            sources.probeCpuClock()
            sources.probeGpuClock()
            areClocksProbed = true
        }

        if (areFrameIntervalsUsed) {
            frameWindow.clear()
        }
        MelonEmulator.setOverlayFrameCaptureEnabled(areFrameIntervalsUsed, captureOwner)
        lastCpuTicks = if (isShown(PerformanceMonitor.CPU)) sources.readCpuTicks() else -1L
        lastCpuTicksNs = System.nanoTime()
        // Likewise for a restart, which would otherwise sample twice a second
        handler.removeCallbacks(sampleRunnable)
        handler.postDelayed(sampleRunnable, SAMPLE_INTERVAL_MS)
    }

    private val areFrameIntervalsUsed get() = PerformanceMonitor.ONE_PERCENT_LOW in config.monitors || config.isFrameTimeGraphShown

    private fun isShown(monitor: PerformanceMonitor) = monitor in config.monitors && monitor in availableMonitors

    private fun sample() {
        if (!isRunning) {
            return
        }
        handler.postDelayed(sampleRunnable, SAMPLE_INTERVAL_MS)
        if (areFrameIntervalsUsed) {
            frameWindow.addSecond { MelonEmulator.drainOverlayFrameIntervals(it) }
        }
        val monitors = config.monitors
        val isFull = config.isFull
        val isTemperatureShown = isShown(PerformanceMonitor.TEMPERATURE)
        // The Full look's clocks and system memory follow their unit's checkbox even where its own value can't be read
        val systemMemory = if (isFull && PerformanceMonitor.RAM in monitors) sources.readSystemMemory() else null
        val values = PerformanceOverlayValues(
            fps = if (isShown(PerformanceMonitor.FPS)) fpsProvider().roundToInt() else null,
            onePercentLowFps = if (isShown(PerformanceMonitor.ONE_PERCENT_LOW)) frameWindow.onePercentLowFps().takeIf { !it.isNaN() }?.roundToInt() else null,
            cpuPercent = if (isShown(PerformanceMonitor.CPU)) sampleCpu() else null,
            cpuClockMhz = if (isFull && PerformanceMonitor.CPU in monitors) sources.readCpuClockMhz() else null,
            cpuTemperatureC = if (isFull && isTemperatureShown) sources.readCpuTemperatureC()?.roundToInt() else null,
            gpuPercent = if (isShown(PerformanceMonitor.GPU)) sources.readGpuBusyPct()?.roundToInt()?.coerceIn(0, 100) else null,
            gpuClockMhz = if (isFull && PerformanceMonitor.GPU in monitors) sources.readGpuClockMhz() else null,
            gpuTemperatureC = if (isFull && isTemperatureShown) sources.readGpuTemperatureC()?.roundToInt() else null,
            ramKb = if (isShown(PerformanceMonitor.RAM)) sources.readResidentSetKb().takeIf { it >= 0 } else null,
            systemUsedKb = systemMemory?.let { (it.totalMem - it.availMem) / 1024 },
            systemTotalKb = systemMemory?.let { it.totalMem / 1024 },
            gpuMemoryKb = if (isShown(PerformanceMonitor.GPU_MEMORY)) MelonEmulator.getGpuMemoryBytes().coerceAtLeast(0) / 1024 else null,
            batteryTemperatureC = if (isFull && isTemperatureShown) sources.readBatteryTemperatureC()?.roundToInt() else null,
            temperatureC = if (!isFull && isTemperatureShown) sources.readTemperatureC()?.roundToInt() else null,
        )
        val builtText = text.build(values, isFull, config.isStacked)
        // A copy for the main thread, as the next sample writes the array again
        val frameTimesMs = if (config.isFrameTimeGraphShown) {
            val count = frameWindow.copyNewestMs(graphFrameTimesMs)
            graphFrameTimesMs.copyOfRange(GRAPH_FRAMES - count, GRAPH_FRAMES)
        } else {
            null
        }
        val sampleGeneration = runGeneration
        mainHandler.post {
            if (sampleGeneration == generation) {
                onSample(builtText, frameTimesMs)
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
