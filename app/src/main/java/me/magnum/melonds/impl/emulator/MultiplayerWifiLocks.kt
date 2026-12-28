package me.magnum.melonds.impl.emulator

import android.content.Context
import android.net.wifi.WifiManager
import androidx.core.content.getSystemService
import me.magnum.melonds.impl.diagnostics.DebugLog

/** Keeps the Wi-Fi awake and open to other players' broadcasts while a multiplayer session is on. */
class MultiplayerWifiLocks(context: Context) {

    private companion object {
        const val TAG = "melonadeDS:multiplayer"
    }

    private val wifiManager = context.applicationContext.getSystemService<WifiManager>()

    // Android only applies it while the screen is on and the app is in front
    private val lowLatencyLock = wifiManager?.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, TAG)?.apply { setReferenceCounted(false) }

    // Without it the Wi-Fi may drop the broadcasts that find a game
    private val multicastLock = wifiManager?.createMulticastLock(TAG)?.apply { setReferenceCounted(false) }

    fun setHeld(isHeld: Boolean) {
        if (isHeld) {
            lowLatencyLock?.acquire()
            multicastLock?.acquire()
        } else {
            lowLatencyLock?.release()
            multicastLock?.release()
        }
        DebugLog.event { "Multiplayer Wi-Fi locks held: $isHeld" }
    }
}
