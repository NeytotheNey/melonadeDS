package me.magnum.melonds.ui.emulator.component

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Handler
import androidx.core.content.getSystemService

/** Holds audio focus for the Oboe stream, which does not handle focus itself, so a call or other media pauses the game. */
class EmulatorAudioFocusManager(
    context: Context,
    handler: Handler,
    private val onAudioFocusLost: () -> Unit,
) {

    /** Whether focus was requested but is not held now (lost, delayed or failed); false before the first request. */
    var isFocusLost = false
        private set

    private val audioManager = context.getSystemService<AudioManager>()
    private val focusRequest = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
        .setAudioAttributes(
            // Matches the native output stream (Usage::Game, with Oboe's default Music content type)
            AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                .build()
        )
        // During a phone call the request is delayed instead of failing, so focus still arrives once the call ends
        .setAcceptsDelayedFocusGain(true)
        .setOnAudioFocusChangeListener({ focusChange ->
            when (focusChange) {
                AudioManager.AUDIOFOCUS_GAIN -> isFocusLost = false
                AudioManager.AUDIOFOCUS_LOSS,
                AudioManager.AUDIOFOCUS_LOSS_TRANSIENT -> {
                    isFocusLost = true
                    onAudioFocusLost()
                }
            }
        }, handler)
        .build()

    /** Requests audio focus; safe while it is already held. */
    fun requestFocus() {
        val result = audioManager?.requestAudioFocus(focusRequest)
        isFocusLost = result != AudioManager.AUDIOFOCUS_REQUEST_GRANTED
    }

    fun abandonFocus() {
        audioManager?.abandonAudioFocusRequest(focusRequest)
        isFocusLost = false
    }
}
