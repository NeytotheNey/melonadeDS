package me.magnum.melonds.ui.emulator.cover

import android.content.res.Configuration
import android.hardware.display.DisplayManager
import android.os.SystemClock
import android.view.Display
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.area.WindowAreaCapability
import androidx.window.area.WindowAreaController
import androidx.window.area.WindowAreaInfo
import androidx.window.area.WindowAreaPresentationSessionCallback
import androidx.window.area.WindowAreaSessionPresenter
import androidx.window.core.ExperimentalWindowApi
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.DebugSwitches
import me.magnum.melonds.impl.layout.SecondaryDisplaySelector
import me.magnum.melonds.ui.emulator.mascot.RindMood
import me.magnum.melonds.ui.emulator.mascot.RindView
import java.util.concurrent.Executor

internal const val COVER_MASCOT_TAG = "CoverMascot"

/** Shows the mascot on a foldable's cover screen while a game runs on the inner one; does nothing on other devices. */
@OptIn(ExperimentalWindowApi::class)
internal class CoverMascotSession(
    private val activity: ComponentActivity,
    private val secondaryDisplaySelector: SecondaryDisplaySelector,
    private val requestLimiter: CoverRequestLimiter,
    private val gameRunning: Flow<Boolean>,
    private val moods: Flow<RindMood>,
    private val settingsRepository: SettingsRepository,
    private val onDisplaysChanged: () -> Unit,
) : DefaultLifecycleObserver {

    // Not touched before the mascot is switched on, so a vendor's fault in it can't reach anyone else
    private val controller by lazy { WindowAreaController.getOrCreate() }
    private var areasJob: Job? = null
    private var area: WindowAreaInfo? = null
    private var status: WindowAreaCapability.Status? = null
    // Null until first told, so a game already running when the activity is recreated isn't taken for a new one
    private var isGameRunning: Boolean? = null
    private var isUnfolded = isInnerScreen(activity.resources.configuration)
    // Set by a resume, a game start or an unfold, not by the area's status: a session the system ends makes the area available again, which would loop
    private var canRequest = false
    private var session: Session? = null
    private var retryJob: Job? = null
    // One retry per resume, so a start that always fails can't loop
    private var hasRetried = false

    // The library runs its callbacks here, and it throws in them when the vendor's side has no presentation
    private val executor = Executor { command ->
        activity.mainExecutor.execute {
            try {
                command.run()
            } catch (e: RuntimeException) {
                DebugLog.warn(COVER_MASCOT_TAG, "A session callback failed", e)
                closeSession("a failed callback")
                if (e is WindowManager.InvalidDisplayException) {
                    retryLater()
                }
            }
        }
    }

    fun register() {
        activity.lifecycle.addObserver(this)
        activity.addOnConfigurationChangedListener { onConfigurationChanged(it) }
        activity.lifecycleScope.launch {
            activity.repeatOnLifecycle(Lifecycle.State.STARTED) {
                gameRunning.collect { onGameRunningChanged(it) }
            }
        }
    }

    override fun onResume(owner: LifecycleOwner) {
        retryJob?.cancel()
        hasRetried = false
        // Not with a session open, or it would come straight back when the system ends it later
        if (session == null) {
            canRequest = true
        }
        if (readMode() == MODE_OFF) {
            closeSession("switched off")
            stopWatchingAreas()
        }
        update()
    }

    /** Call before the activity finishes: the system only lets the app on top close the session, which it no longer is in onStop(). */
    fun onFinishing() {
        retryJob?.cancel()
        canRequest = false
        closeSession("the game closes")
    }

    override fun onStop(owner: LifecycleOwner) {
        // After Home the close fails and the system ends the session itself; no callback comes while the app is still on top
        retryJob?.cancel()
        update()
        stopWatchingAreas()
    }

    /** For a return soon after Home, when the last session's display is still going away and takes the new session's window with it. */
    private fun retryLater() {
        if (hasRetried) {
            return
        }
        hasRetried = true
        retryJob = activity.lifecycleScope.launch {
            delay(RETRY_DELAY_MS)
            if (session == null) {
                log("trying once more")
                canRequest = true
                update()
            }
        }
    }

    private fun onConfigurationChanged(configuration: Configuration) {
        val wasUnfolded = isUnfolded
        isUnfolded = isInnerScreen(configuration)
        if (isUnfolded != wasUnfolded) {
            log("unfolded=$isUnfolded (${configuration.smallestScreenWidthDp} dp)")
            canRequest = isUnfolded
            if (isUnfolded) {
                requestLimiter.onUnfolded()
            }
            update()
        }
    }

    private fun onGameRunningChanged(isRunning: Boolean) {
        if (isRunning && isGameRunning == false) {
            canRequest = true
        }
        isGameRunning = isRunning
        update()
    }

    private fun watchAreas() {
        if (areasJob != null) {
            return
        }
        // Not Main.immediate, which could run update() again before the job is stored
        areasJob = activity.lifecycleScope.launch(Dispatchers.Main) {
            controller.windowAreaInfos
                .catch { DebugLog.warn(COVER_MASCOT_TAG, "Could not read the window areas", it) }
                .collect { onAreasChanged(it) }
        }
    }

    private fun stopWatchingAreas() {
        areasJob?.cancel()
        areasJob = null
        // It may be old by the time they're watched again
        area = null
        status = null
    }

    private fun onAreasChanged(areas: List<WindowAreaInfo>) {
        val newArea = areas.firstOrNull { it.type == WindowAreaInfo.Type.TYPE_REAR_FACING }
        val newStatus = newArea?.getCapability(WindowAreaCapability.Operation.OPERATION_PRESENT_ON_AREA)?.status
        if (newArea == null || newStatus != status) {
            val transferStatus = newArea?.getCapability(WindowAreaCapability.Operation.OPERATION_TRANSFER_ACTIVITY_TO_AREA)?.status
            log("areas=${areas.size} present=$newStatus transfer=$transferStatus metrics=${newArea?.metrics?.bounds}")
        }
        area = newArea
        status = newStatus
        update()
    }

    private fun update() {
        val state = activity.lifecycle.currentState
        if (isGameRunning != true || !isUnfolded || !state.isAtLeast(Lifecycle.State.STARTED)) {
            closeSession("gameRunning=$isGameRunning unfolded=$isUnfolded state=$state")
            return
        }
        if (session != null || !canRequest || !state.isAtLeast(Lifecycle.State.RESUMED)) {
            return
        }
        val mode = readMode()
        if (mode == MODE_OFF) {
            canRequest = false
            return
        }
        watchAreas()
        val area = area ?: return
        if (status == WindowAreaCapability.Status.WINDOW_AREA_STATUS_AVAILABLE) {
            request(area, mode)
        }
    }

    private fun request(area: WindowAreaInfo, mode: Int) {
        canRequest = false
        when (requestLimiter.tryRequest()) {
            CoverRequestLimiter.Result.ALLOWED -> Unit
            CoverRequestLimiter.Result.NEWLY_BLOCKED -> {
                DebugLog.warn(COVER_MASCOT_TAG, "Too many requests, so none until a minute without one or a later unfold")
                return
            }
            CoverRequestLimiter.Result.STILL_BLOCKED -> return
        }
        val newSession = Session(isAnimated = mode != MODE_STILL)
        session = newSession
        log("request, mode $mode, ${describeDisplays()}")
        secondaryDisplaySelector.onCoverScreenRequested(activity)
        try {
            controller.presentContentOnWindowArea(area.token, activity, executor, newSession)
        } catch (e: RuntimeException) {
            newSession.onSessionEnded(e)
        }
    }

    private fun closeSession(reason: String) {
        val openSession = session ?: return
        log("closing: $reason")
        session = null
        openSession.close()
    }

    // The setting alone in a release build, where the switch isn't read
    private fun readMode() = DebugSwitches.readInt("covermascot", if (settingsRepository.isCoverMascotEnabled()) MODE_ANIMATED else MODE_OFF)

    private fun describeDisplays(): String {
        val displays = activity.getSystemService<DisplayManager>()?.displays.orEmpty()
        return "displays: " + displays.joinToString { "${it.displayId} '${it.name}' flags=0x${it.flags.toString(16)}" }
    }

    private fun log(message: String) = DebugLog.info(COVER_MASCOT_TAG, message)

    private inner class Session(private val isAnimated: Boolean) : WindowAreaPresentationSessionCallback {
        private val requestTime = SystemClock.elapsedRealtime()
        private var presenter: WindowAreaSessionPresenter? = null
        private var view: RindView? = null
        private var moodJob: Job? = null
        private var isClosed = false

        fun close() {
            isClosed = true
            // Without a presenter the session hasn't started yet, and onSessionStarted() closes it
            presenter?.let { closePresenter(it) }
        }

        // This calls the vendor's code, also from onStop(), where a throw would end the game
        private fun closePresenter(presenter: WindowAreaSessionPresenter) {
            try {
                presenter.close()
            } catch (e: RuntimeException) {
                DebugLog.warn(COVER_MASCOT_TAG, "Could not close the session", e)
            }
        }

        override fun onSessionStarted(session: WindowAreaSessionPresenter) {
            presenter = session
            val display = ContextCompat.getDisplayOrDefault(session.context)
            log("started after ${sinceRequest()} ms on display ${display.displayId}: ${describe(display)}, ${describeDisplays()}")
            if (display.displayId == Display.DEFAULT_DISPLAY) {
                DebugLog.warn(COVER_MASCOT_TAG, "The session doesn't name its display, so every new display counts as the cover screen")
            } else {
                secondaryDisplaySelector.onCoverScreenFound(display.displayId)
            }
            if (isClosed) {
                closePresenter(session)
                return
            }

            session.window?.apply {
                // Touchable, so a touch ends here and not in what's behind it
                addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
                attributes = attributes.apply { preferredRefreshRate = RindView.MAX_FPS }
            } ?: DebugLog.warn(COVER_MASCOT_TAG, "The session has no window, so it may take the focus")
            val newView = RindView(session.context, settingsRepository, isAnimated)
            view = newView
            session.setContentView(newView)
            moodJob = activity.lifecycleScope.launch { moods.collect { newView.setMood(it) } }
            // A monitor plugged in since the request was held back until the cover screen's ID was known
            onDisplaysChanged()
        }

        override fun onContainerVisibilityChanged(isVisible: Boolean) {
            log("visible=$isVisible after ${sinceRequest()} ms")
            view?.isHostVisible = isVisible
        }

        override fun onSessionEnded(t: Throwable?) {
            log("ended by ${if (isClosed) "us" else "the system"} after ${sinceRequest()} ms, error=$t")
            isClosed = true
            presenter = null
            moodJob?.cancel()
            view = null
            if (session === this) {
                session = null
            }
            // A newer session may be waiting for its own cover screen
            if (session == null) {
                secondaryDisplaySelector.onCoverScreenReleased()
            }
            if (activity.lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED) && !activity.isFinishing) {
                onDisplaysChanged()
            }
        }

        private fun sinceRequest() = SystemClock.elapsedRealtime() - requestTime

        private fun describe(display: Display): String {
            val rates = display.supportedModes.joinToString { "${it.physicalWidth}x${it.physicalHeight}@${it.refreshRate}" }
            return "${display.mode.physicalWidth}x${display.mode.physicalHeight} (modes $rates)"
        }
    }

    private companion object {
        const val MODE_OFF = 0
        const val MODE_ANIMATED = 1
        const val MODE_STILL = 2
        const val RETRY_DELAY_MS = 2000L
        const val INNER_SCREEN_MIN_WIDTH_DP = 600

        // Not from FoldingFeature, which could go missing in the dual-screen state itself and restart the session forever
        fun isInnerScreen(configuration: Configuration) = configuration.smallestScreenWidthDp >= INNER_SCREEN_MIN_WIDTH_DP
    }
}
