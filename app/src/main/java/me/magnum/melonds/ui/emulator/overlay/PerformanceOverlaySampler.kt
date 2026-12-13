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

/** Samples the overlay's values once a second on its own thread while started, and gives each text to [onText] on the main thread. */
internal class PerformanceOverlaySampler(
    context: Context,
    gapPx: Int,
    private val fpsProvider: () -> Float,
    private val onText: (CharSequence) -> Unit,
) {

    /** What a run samples and how its text is laid out; [isFull] adds the clocks, a temperature per unit and the system's memory. */
    data class Config(val monitors: Set<PerformanceMonitor>, val isFull: Boolean, val isStacked: Boolean)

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
    // Main thread: bumped by each start and stop, so a text from an earlier run is dropped
    private var generation = 0

    // Sampler thread only from here on
    private val sources by lazy(LazyThreadSafetyMode.NONE) { PerformanceOverlaySources(appContext) }
    private val frameWindow by lazy(LazyThreadSafetyMode.NONE) { FrameIntervalWindow(ONE_PERCENT_LOW_WINDOW_SECONDS, MAX_FRAMES_PER_SECOND) }
    private val text = PerformanceOverlayText(gapPx)
    private val probedMonitors = EnumSet.noneOf(PerformanceMonitor::class.java)
    private val availableMonitors = EnumSet.of(PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW)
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
                PerformanceMonitor.FPS, PerformanceMonitor.ONE_PERCENT_LOW, PerformanceMonitor.GPU_MEMORY -> true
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

    private fun isShown(monitor: PerformanceMonitor) = monitor in config.monitors && monitor in availableMonitors

    private fun sample() {
        if (!isRunning) {
            return
        }
        handler.postDelayed(sampleRunnable, SAMPLE_INTERVAL_MS)
        text.clear(config.isStacked)
        if (isShown(PerformanceMonitor.FPS)) {
            text.addFps(fpsProvider().roundToInt())
        }
        if (isShown(PerformanceMonitor.ONE_PERCENT_LOW)) {
            frameWindow.addSecond { MelonEmulator.drainOverlayFrameIntervals(it) }
            val onePercentLow = frameWindow.onePercentLowFps()
            if (!onePercentLow.isNaN()) text.addItem("1%", onePercentLow.roundToInt().toString())
        }
        val cpuPercent = if (isShown(PerformanceMonitor.CPU)) sampleCpu()?.let { PerformanceOverlayText.percent(it) } else null
        val gpuPercent = if (isShown(PerformanceMonitor.GPU)) {
            sources.readGpuBusyPct()?.let { PerformanceOverlayText.percent(it.roundToInt().coerceIn(0, 100)) }
        } else {
            null
        }
        val ram = if (isShown(PerformanceMonitor.RAM)) sources.readResidentSetKb().takeIf { it >= 0 }?.let { PerformanceOverlayText.memory(it) } else null
        val gpuMemory = if (isShown(PerformanceMonitor.GPU_MEMORY)) {
            PerformanceOverlayText.memory(MelonEmulator.getGpuMemoryBytes().coerceAtLeast(0) / 1024)
        } else {
            null
        }
        val isTemperatureShown = isShown(PerformanceMonitor.TEMPERATURE)
        if (config.isFull) {
            // The clocks follow their unit's checkbox even where its use can't be read, and each unit carries its own temperature
            val cpuClock = if (PerformanceMonitor.CPU in config.monitors) sources.readCpuClockMhz()?.let { PerformanceOverlayText.clock(it) } else null
            val gpuClock = if (PerformanceMonitor.GPU in config.monitors) sources.readGpuClockMhz()?.let { PerformanceOverlayText.clock(it) } else null
            text.addItem("CPU", cpuPercent, cpuClock, temperature(isTemperatureShown) { sources.readCpuTemperatureC() })
            text.addItem("GPU", gpuPercent, gpuClock, temperature(isTemperatureShown) { sources.readGpuTemperatureC() })
            text.addItem("RAM", ram)
            if (PerformanceMonitor.RAM in config.monitors) {
                sources.readSystemMemory()?.let { text.addItem("SYS", PerformanceOverlayText.memoryOfTotal((it.totalMem - it.availMem) / 1024, it.totalMem / 1024)) }
            }
            text.addItem("VRAM", gpuMemory)
            text.addItem("BAT", temperature(isTemperatureShown) { sources.readBatteryTemperatureC() })
        } else {
            text.addItem("CPU", cpuPercent)
            text.addItem("GPU", gpuPercent)
            text.addItem("RAM", ram)
            text.addItem("VRAM", gpuMemory)
            temperature(isTemperatureShown) { sources.readTemperatureC() }?.let { text.addUnlabeledItem("TEMP", it) }
        }

        val builtText = text.build()
        val textGeneration = runGeneration
        mainHandler.post {
            if (textGeneration == generation) {
                onText(builtText)
            }
        }
    }

    private inline fun temperature(isShown: Boolean, read: () -> Double?): String? {
        return if (isShown) read()?.let { PerformanceOverlayText.temperature(it.roundToInt()) } else null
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
