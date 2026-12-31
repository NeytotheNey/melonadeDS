package me.magnum.melonds.ui.emulator.gbamascot

import android.content.Intent
import android.content.res.Configuration
import android.graphics.Color
import android.hardware.display.DisplayManager
import android.os.Bundle
import android.view.Display
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import androidx.activity.addCallback
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import androidx.core.view.updateLayoutParams
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import dagger.hilt.android.AndroidEntryPoint
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import me.magnum.melonds.R
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.extensions.isDeviceInUse
import me.magnum.melonds.extensions.setupGameSystemBars
import me.magnum.melonds.impl.layout.BuiltInPanels
import me.magnum.melonds.impl.layout.GbaScreenPlacement
import me.magnum.melonds.ui.emulator.companion.CompanionGame
import me.magnum.melonds.ui.emulator.companion.CompanionView
import me.magnum.melonds.ui.emulator.mascot.RindView
import javax.inject.Inject

/** Rind, or the companion of a game that has one, on the screen a GBA game leaves free, in a task of his own so that any other app can cover him; GbaMascotHost runs it. */
@AndroidEntryPoint
class GbaMascotActivity : AppCompatActivity() {

    @Inject
    lateinit var stage: GbaMascotStage

    @Inject
    lateinit var settingsRepository: SettingsRepository

    @Inject
    lateinit var builtInPanels: BuiltInPanels

    // The rate depends on both panels, and the other one can come or change while he shows
    private val displayListener = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) = askForGameRefreshRate()
        override fun onDisplayRemoved(displayId: Int) = askForGameRefreshRate()
        override fun onDisplayChanged(displayId: Int) = askForGameRefreshRate()
    }

    private var closeButton: MascotCloseButton? = null

    // Rind or the game's companion, under the close button
    private var content: View? = null

    /** Whether this is the app in use, which its window can't tell. */
    var isTopResumed = false
        private set

    /** Whether another app or the launcher came over him; kept through a later sleep, until he shows again. */
    var isCovered = false
        private set

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The keys stay with the game, also after a tap here
        window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)
        stage.onActivityCreated(this)
        val game = stage.game.value
        if (game == null) {
            // Restored by Android without a game, or the game closed before he was up
            finishAndRemoveTask()
            stage.onClosing()
            stage.checkFocus?.invoke()
            return
        }
        // Back is for the game; closing him is what the button is for
        onBackPressedDispatcher.addCallback(this) { stage.checkFocus?.invoke() }
        window.setupGameSystemBars(showStatusBar = false)
        val newContent = createContent(game)
        content = newContent
        val button = createCloseButton()
        closeButton = button
        setContentView(FrameLayout(this).apply {
            addView(newContent)
            val size = (MascotCloseButton.SIZE_DP * resources.displayMetrics.density).toInt()
            addView(button, FrameLayout.LayoutParams(size, size, Gravity.TOP or Gravity.END))
        })
        lifecycleScope.launch {
            stage.game.first { it == null }
            finishAndRemoveTask()
        }
        showGame()
    }

    private fun createContent(game: GbaMascotStage.Game): View = game.companion?.let { createCompanionView(it) } ?: createRindView(game.isAnimated)

    private fun <State : Any> createCompanionView(companion: CompanionGame<State>) = CompanionView(this, companion, ::placeCloseButton).apply {
        setOnClickListener { closeButton?.show() }
    }

    private fun createRindView(isAnimated: Boolean) = RindView(this, settingsRepository, isAnimated).apply {
        contentDescription = getString(R.string.rind)
        setOnClickListener { closeButton?.show() }
    }

    private fun createCloseButton() = MascotCloseButton(this, settingsRepository).apply {
        setOnClickListener { stage.game.value?.onClosed?.invoke() }
    }

    /** At the end corner, or at the start one for a companion's screen with something to tap at the end. */
    private fun placeCloseButton(isAtStart: Boolean) {
        val button = closeButton ?: return
        val newGravity = Gravity.TOP or if (isAtStart) Gravity.START else Gravity.END
        if ((button.layoutParams as FrameLayout.LayoutParams).gravity != newGravity) {
            button.hide()
            button.updateLayoutParams<FrameLayout.LayoutParams> { gravity = newGravity }
        }
    }

    private fun showGame() {
        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                // Another game when the emulator's activity is recreated
                stage.game.collectLatest { game ->
                    if (game != null) {
                        updateContent(game)
                    }
                }
            }
        }
    }

    private suspend fun updateContent(game: GbaMascotStage.Game) {
        val hasCompanion = game.companion != null
        if (game.companion !== (content as? CompanionView<*>)?.game) {
            replaceContent(createContent(game))
        }
        closeButton?.apply {
            contentDescription = getString(if (hasCompanion) R.string.close_companion else R.string.close_rind)
            // Its light lines are made for Rind's black
            setBackgroundColor(if (hasCompanion) Color.BLACK else Color.TRANSPARENT)
            // The companion's screen is not mirrored
            (parent as View).layoutDirection = if (hasCompanion) View.LAYOUT_DIRECTION_LTR else View.LAYOUT_DIRECTION_INHERIT
        }
        when (val view = content) {
            is CompanionView<*> -> view.followGame()
            is RindView -> game.moods.collect { view.setMood(it) }
        }
    }

    private fun replaceContent(newContent: View) {
        val parent = content?.parent as? ViewGroup ?: return
        parent.removeView(content)
        parent.addView(newContent, 0)
        content = newContent
        placeCloseButton(isAtStart = false)
    }

    /** Asks for the same rate as the game's window, since Android picks both panels' rates from what is drawn on either; also in fast-forward, when the game's asks for none. */
    private fun askForGameRefreshRate() {
        val mode = builtInPanels.findGbaMode(ContextCompat.getDisplayOrDefault(this))
        val modeId = mode?.id ?: 0
        val refreshRate = mode?.refreshRate ?: 0f
        if (window.attributes.preferredDisplayModeId != modeId || window.attributes.preferredRefreshRate != refreshRate) {
            window.attributes = window.attributes.apply {
                preferredDisplayModeId = modeId
                // Counts while the mode is not one of the display's, as right after a move
                preferredRefreshRate = refreshRate
            }
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        // After a display move the app still reports the old display, whose modes have other IDs; one frame of delay fixes it
        window.decorView.post { askForGameRefreshRate() }
    }

    override fun onStart() {
        super.onStart()
        isCovered = false
        askForGameRefreshRate()
        getSystemService<DisplayManager>()?.registerDisplayListener(displayListener, null)
        closeButton?.show()
    }

    override fun onStop() {
        super.onStop()
        getSystemService<DisplayManager>()?.unregisterDisplayListener(displayListener)
        isCovered = GbaScreenPlacement.isMascotCovered(isDeviceInUse(), ContextCompat.getDisplayOrDefault(this).state == Display.STATE_ON)
    }

    // A start that brings him to the front or to the other screen
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        closeButton?.show()
    }

    override fun onTopResumedActivityChanged(isTopResumedActivity: Boolean) {
        super.onTopResumedActivityChanged(isTopResumedActivity)
        isTopResumed = isTopResumedActivity
        if (isTopResumedActivity) {
            stage.checkFocus?.invoke()
        }
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        // Asks again if he is still the app in use since an earlier touch
        if (event.actionMasked == MotionEvent.ACTION_DOWN) {
            stage.checkFocus?.invoke()
        }
        return super.dispatchTouchEvent(event)
    }

    override fun onDestroy() {
        super.onDestroy()
        stage.onActivityDestroyed(this)
    }
}
