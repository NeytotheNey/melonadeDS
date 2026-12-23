package me.magnum.melonds.ui.emulator.launch

import android.animation.ValueAnimator
import android.content.res.Configuration
import android.os.Handler
import android.os.SystemClock
import android.view.SurfaceView
import androidx.activity.ComponentActivity
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.tween
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.snapshotFlow
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.MotionDurationScale
import androidx.compose.ui.unit.IntRect
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.diagnostics.LogTags
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalMotion
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.pause.GameSurface
import me.magnum.melonds.ui.emulator.pause.findShownScreens
import me.magnum.melonds.ui.emulator.render.ExternalPresentation
import me.magnum.melonds.ui.emulator.render.FrameRenderCoordinator

// The most the card still covers a game that is ready
private const val MAX_COVER_MILLIS = 250

// A start by address looks the game up first, which is mostly too short for a word
private const val LOOKUP_TEXT_DELAY_MILLIS = 500L

// UI frames the screens have to stay in place before the card opens toward them, as the two displays lay out one after the other
private const val SETTLED_FRAMES = 2

/** Covers the emulator screen while a game loads: with the game's card that splits into the two screens, or a plain screen; it only watches the loading and holds nothing back. Main thread only. */
internal class LaunchCardHost(
    private val activity: ComponentActivity,
    private val handler: Handler,
    private val settingsRepository: SettingsRepository,
    private val romIconProvider: RomIconProvider,
    private val frameRenderCoordinator: FrameRenderCoordinator,
    private val mainLayoutView: RuntimeLayoutView,
    private val mainSurfaceView: SurfaceView,
    private val presentation: () -> ExternalPresentation?,
    private val onCardShownChanged: (Boolean) -> Unit,
) {
    private val launch = mutableStateOf<GameLaunch?>(null)
    // The presentation that shows its part of the card
    private var cardPresentation: ExternalPresentation? = null
    private var times = LaunchTimes()

    @Composable
    fun Content() {
        launch.value?.let { current ->
            key(current) {
                val rom = current.cardRom
                if (rom == null) {
                    LoadingScreen(current)
                } else {
                    LaunchCard(current, rom, LaunchDisplay.MAIN, romIconProvider::getCachedGameTint, romIconProvider::loadGameTint)
                    LaunchedEffect(current) { playCard(current, rom) }
                }
            }
        }
    }

    fun onStateChanged(state: EmulatorState) {
        when (state) {
            is EmulatorState.ValidatingRom -> show(state.rom, isLookup = false)
            EmulatorState.LoadingRom -> show(null, isLookup = true)
            is EmulatorState.ValidatingFirmware,
            EmulatorState.LoadingFirmware -> show(null, isLookup = false)
            is EmulatorState.RunningRom,
            is EmulatorState.RunningFirmware -> onRunning()
            else -> hide()
        }
    }

    /** Drops the card and what waits for the first frame, also for the activity's onDestroy(). */
    fun hide() {
        frameRenderCoordinator.setFirstFrameListener(null)
        cardPresentation?.setLaunchContent(null)
        cardPresentation = null
        launch.value = null
        onCardShownChanged(false)
    }

    private fun show(rom: Rom?, isLookup: Boolean) {
        hide()
        val style = settingsRepository.getTerminalStyle()
        val splits = terminalMotion(style.effects, if (ValueAnimator.areAnimatorsEnabled()) 1f else 0f).splits
        val isDark = activity.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
        launch.value = GameLaunch(rom.takeIf { splits }, style, isDark, if (isLookup && splits) LOOKUP_TEXT_DELAY_MILLIS else 0L)
        times = LaunchTimes()
        onCardShownChanged(launch.value?.cardRom != null)
    }

    private fun onRunning() {
        // None for an activity made again over a running game
        val current = launch.value ?: return
        times.running = times.now()
        if (current.cardRom == null) hide()
        frameRenderCoordinator.setFirstFrameListener { handler.post { onFirstFrame(current) } }
    }

    private fun onFirstFrame(shown: GameLaunch) {
        times.firstFrame = times.now()
        shown.firstFrame.complete(Unit)
        if (shown.cardRom == null) times.log(hasCard = false)
    }

    /** Runs the card's way: open until the halves are over the screens, wait for the game's first frame, close. */
    private suspend fun playCard(current: GameLaunch, rom: Rom) {
        // The system's animator scale may not make the game wait longer
        withContext(UnscaledMotion) {
            coroutineScope {
                val watching = launch { watchAreas(current, rom) }
                val opening = launch {
                    current.animateTo(LAUNCH_HOLD_END)
                    snapshotFlow { current.areas }.first { it.isNotEmpty() }
                    current.animateTo(LAUNCH_OPEN_END)
                }
                current.firstFrame.await()
                opening.cancelAndJoin()
                if (current.areas.isNotEmpty()) current.animateTo(1f, MAX_COVER_MILLIS)
                watching.cancel()
            }
        }
        times.end = times.now()
        times.log(hasCard = true)
        if (launch.value === current) hide()
    }

    private suspend fun GameLaunch.animateTo(target: Float, maxMillis: Int = Int.MAX_VALUE) {
        val millis = ((target - progress.value) * TerminalMotion.SPLIT_MS).toInt().coerceIn(0, maxMillis)
        progress.animateTo(target, tween(millis, easing = LinearEasing))
    }

    /** Keeps the card's targets on the game's screens, which come with the layout and move when the window does. */
    private suspend fun watchAreas(current: GameLaunch, rom: Rom) {
        var last = emptyList<LaunchArea>()
        var settledFrames = 0
        while (true) {
            withFrameNanos {}
            if (times.shown == 0L) times.shown = times.now()
            showOnPresentation(current, rom)
            val areas = findAreas(rom)
            settledFrames = if (areas == last) settledFrames + 1 else 0
            last = areas
            if (areas.isNotEmpty() && settledFrames >= SETTLED_FRAMES) current.areas = areas
        }
    }

    private fun findAreas(rom: Rom): List<LaunchArea> {
        val second = presentation()?.let { GameSurface(it.layoutView, it.surfaceView) }
        return findShownScreens(listOfNotNull(GameSurface(mainLayoutView, mainSurfaceView), second), rom.system).map {
            val display = if (it.surfaceView === mainSurfaceView) LaunchDisplay.MAIN else LaunchDisplay.SECOND
            LaunchArea(display, IntRect(it.area.left, it.area.top, it.area.right, it.area.bottom))
        }
    }

    // Looked up each time, since the presentation can come late or be made again
    private fun showOnPresentation(current: GameLaunch, rom: Rom) {
        val shown = presentation()
        if (shown === cardPresentation) return
        cardPresentation?.setLaunchContent(null)
        cardPresentation = shown
        shown?.setLaunchContent { LaunchCard(current, rom, LaunchDisplay.SECOND, romIconProvider::getCachedGameTint, romIconProvider::loadGameTint) }
    }

    private object UnscaledMotion : MotionDurationScale {
        override val scaleFactor = 1f
    }
}

/** When the steps of a launch came, in ms after the screen began to cover it; 0 for a step that didn't. */
private class LaunchTimes {
    private val start = SystemClock.elapsedRealtime()
    var shown = 0L
    var running = 0L
    var firstFrame = 0L
    var end = 0L

    fun now() = SystemClock.elapsedRealtime() - start

    /** debug.melonade.launchlog: one line for each start. */
    fun log(hasCard: Boolean) {
        if (DebugSwitches.readInt("launchlog", 0) != 0) {
            DebugLog.info(LogTags.DEBUG, "LAUNCHCARD: card ${if (hasCard) 1 else 0}, shown $shown, running $running, first frame $firstFrame, end $end ms")
        }
    }
}
