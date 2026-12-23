package me.magnum.melonds.ui.emulator.launch

import android.animation.ValueAnimator
import android.content.res.Configuration
import android.os.Handler
import android.os.SystemClock
import android.view.SurfaceView
import android.view.View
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.diagnostics.LogTags
import me.magnum.melonds.impl.roms.RomIconProvider
import me.magnum.melonds.ui.common.crest.crestSeed
import me.magnum.melonds.ui.common.crest.gameTint
import me.magnum.melonds.ui.common.terminal.TerminalMotion
import me.magnum.melonds.ui.common.terminal.terminalMotion
import me.magnum.melonds.ui.emulator.RuntimeLayoutView
import me.magnum.melonds.ui.emulator.model.ConnectedControllersState
import me.magnum.melonds.ui.emulator.model.EmulatorState
import me.magnum.melonds.ui.emulator.pause.GameSurface
import me.magnum.melonds.ui.emulator.pause.findShownScreens
import me.magnum.melonds.ui.emulator.render.ExternalPresentation
import me.magnum.melonds.ui.emulator.render.FrameRenderCoordinator

// The most the card still covers a game that is ready
private const val MAX_COVER_MILLIS = 250

// How long the card waits for the first frame of a game that runs; a shader build can take longer and shows its own text
private const val MAX_FIRST_FRAME_WAIT_MILLIS = 3000L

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
    private val expectedLayout: StateFlow<ExpectedLayout?>,
    private val controllersState: StateFlow<ConnectedControllersState>,
    private val onLaunchShown: () -> Unit,
    private val onCardShownChanged: (Boolean) -> Unit,
) {
    private val launch = mutableStateOf<GameLaunch?>(null)
    // The presentation that shows its part of the card
    private var cardPresentation: ExternalPresentation? = null
    // Whether something the card's targets hang on may have changed, so nothing polls while the game loads
    private val areaChanges = Channel<Unit>(Channel.CONFLATED)
    private val surfaceLayoutListener = View.OnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> areaChanges.trySend(Unit) }
    private val stopWaiting = Runnable { launch.value?.firstFrame?.complete(false) }

    @Composable
    fun Content() {
        launch.value?.let { current ->
            key(current) {
                val card = current.card
                if (card == null) {
                    LoadingScreen(current)
                } else {
                    LaunchCard(current, card, LaunchDisplay.MAIN)
                    LaunchedEffect(current) { playCard(current, card) }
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

    /** A menu or a dialog holds the game, whose first frame may then not come. */
    fun onGamePaused() {
        if (launch.value?.isRunning == true) hide()
    }

    /** The presentation may have come, gone or been made again. */
    fun onDisplaysChanged() {
        areaChanges.trySend(Unit)
    }

    /** Drops the card and what waits for the first frame, also for the activity's onDestroy(). */
    fun hide() {
        if (launch.value?.isRunning == true) onLaunchShown()
        handler.removeCallbacks(stopWaiting)
        frameRenderCoordinator.setFirstFrameListener(null)
        mainSurfaceView.removeOnLayoutChangeListener(surfaceLayoutListener)
        leavePresentation()
        launch.value = null
        onCardShownChanged(false)
    }

    private fun show(rom: Rom?, isLookup: Boolean) {
        hide()
        val style = settingsRepository.getTerminalStyle()
        val splits = terminalMotion(style.effects, if (ValueAnimator.areAnimatorsEnabled()) 1f else 0f).splits
        val isDark = activity.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
        val card = rom?.takeIf { splits }?.let { GameCard(it, Color(getTint(it))) }
        launch.value = GameLaunch(card, style, isDark, if (isLookup && splits) LOOKUP_TEXT_DELAY_MILLIS else 0L)
        if (card != null) mainSurfaceView.addOnLayoutChangeListener(surfaceLayoutListener)
        onCardShownChanged(card != null)
    }

    // Never read from the ROM here, as the emulator may be unpacking the same archive now
    private fun getTint(rom: Rom): Int = romIconProvider.getCachedGameTint(rom) ?: gameTint(null, crestSeed(rom))

    private fun onRunning() {
        // None for an activity made again over a running game
        val current = launch.value ?: return
        current.isRunning = true
        current.times.running = current.times.now()
        if (current.card == null) hide() else handler.postDelayed(stopWaiting, MAX_FIRST_FRAME_WAIT_MILLIS)
        frameRenderCoordinator.setFirstFrameListener { handler.post { onFirstFrame(current) } }
    }

    // The launch can be gone by now, so this touches nothing but its own times
    private fun onFirstFrame(shown: GameLaunch) {
        shown.times.firstFrame = shown.times.now()
        shown.firstFrame.complete(true)
        if (shown.card == null) shown.times.log(hasCard = false)
    }

    /** Runs the card's way: open until the halves are over the screens, wait for the game's first frame, close. */
    private suspend fun playCard(current: GameLaunch, card: GameCard) {
        // The system's animator scale may not make the game wait longer
        withContext(UnscaledMotion) {
            coroutineScope {
                val watching = launch {
                    launch { combine(expectedLayout, controllersState) { _, _ -> }.collect { areaChanges.trySend(Unit) } }
                    watchAreas(current, card)
                }
                val opening = launch {
                    current.animateTo(LAUNCH_HOLD_END)
                    snapshotFlow { current.areas }.first { it.isNotEmpty() }
                    current.animateTo(LAUNCH_OPEN_END)
                }
                val hasFrame = current.firstFrame.await()
                opening.cancelAndJoin()
                watching.cancelAndJoin()
                // Hidden meanwhile, which stops this only with the next composition
                if (hasFrame && launch.value === current) {
                    // A quick start can be ready before the expected screens have settled
                    val expected = current.areas.ifEmpty { findExpectedAreas(card.rom) }
                    val areas = launchClosingAreas(expected, findShownAreas(card.rom), hasOpened = current.progress.value > LAUNCH_HOLD_END)
                    if (areas.isNotEmpty()) {
                        current.areas = areas
                        current.animateTo(1f, MAX_COVER_MILLIS)
                    }
                }
            }
        }
        current.times.end = current.times.now()
        current.times.log(hasCard = true)
        if (launch.value === current) hide()
    }

    private suspend fun GameLaunch.animateTo(target: Float, maxMillis: Int = Int.MAX_VALUE) {
        val millis = ((target - progress.value) * TerminalMotion.SPLIT_MS).toInt().coerceIn(0, maxMillis)
        progress.animateTo(target, tween(millis, easing = LinearEasing))
    }

    /** Keeps the card's targets on the expected screens, which move when the window or its displays do. */
    private suspend fun watchAreas(current: GameLaunch, card: GameCard) {
        var last = emptyList<LaunchArea>()
        var settledFrames = 0
        while (true) {
            withFrameNanos {}
            // Hidden meanwhile, which stops this only with the next composition
            if (launch.value !== current) return
            if (current.times.shown == 0L) current.times.shown = current.times.now()
            showOnPresentation(current, card)
            val areas = findExpectedAreas(card.rom)
            settledFrames = if (areas == last) settledFrames + 1 else 0
            last = areas
            if (settledFrames >= SETTLED_FRAMES) {
                if (areas.isNotEmpty()) current.areas = areas
                areaChanges.receive()
                settledFrames = 0
            }
        }
    }

    /** Where the settings of [rom] put its screens. Not asked of the layout's views: before the first frame they have no place, or the last game's width and swap. */
    private fun findExpectedAreas(rom: Rom): List<LaunchArea> {
        val expected = expectedLayout.value ?: return emptyList()
        // The surfaces' sizes, as the second display's layout view is gone until it has a layout
        val main = IntSize(mainSurfaceView.width, mainSurfaceView.height)
        val second = presentation()?.surfaceView?.let { IntSize(it.width, it.height) }
        return expected.areas(rom.system, mainLayoutView.willHideGameButtons(expected.softInputBehaviour), main, second)
    }

    /** Where the game's first frame was drawn. */
    private fun findShownAreas(rom: Rom): List<LaunchArea> {
        val surfaces = listOfNotNull(GameSurface(mainLayoutView, mainSurfaceView), presentation()?.let { GameSurface(it.layoutView, it.surfaceView) })
        return findShownScreens(surfaces, rom.system).map {
            val display = if (it.surfaceView === mainSurfaceView) LaunchDisplay.MAIN else LaunchDisplay.SECOND
            LaunchArea(display, IntRect(it.area.left, it.area.top, it.area.right, it.area.bottom))
        }
    }

    // Looked up each time, since the presentation can come late or be made again
    private fun showOnPresentation(current: GameLaunch, card: GameCard) {
        val shown = presentation()
        if (shown === cardPresentation) return
        leavePresentation()
        cardPresentation = shown
        shown?.surfaceView?.addOnLayoutChangeListener(surfaceLayoutListener)
        shown?.setLaunchContent { LaunchCard(current, card, LaunchDisplay.SECOND) }
    }

    private fun leavePresentation() {
        cardPresentation?.surfaceView?.removeOnLayoutChangeListener(surfaceLayoutListener)
        cardPresentation?.setLaunchContent(null)
        cardPresentation = null
    }

    private object UnscaledMotion : MotionDurationScale {
        override val scaleFactor = 1f
    }
}

/** When the steps of a launch came, in ms after the screen began to cover it; 0 for a step that didn't. */
internal class LaunchTimes {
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
