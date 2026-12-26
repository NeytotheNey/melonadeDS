package me.magnum.melonds.ui.emulator.mascot

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import androidx.core.content.ContextCompat
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.onStart
import kotlinx.coroutines.flow.transformLatest

private const val SAVED_MOOD_MS = 2000L
private const val LOW_BATTERY_PERCENT = 15

/** Rind's mood during a game; listens to the battery only while it's collected. */
internal fun rindMoodFlow(context: Context, isPaused: Flow<Boolean>, stateSaved: Flow<Unit>, isFastForwarding: Flow<Boolean>): Flow<RindMood> {
    return combine(isPaused, justSavedFlow(stateSaved), isFastForwarding, batteryLowFlow(context), ::pickRindMood).distinctUntilChanged()
}

@OptIn(ExperimentalCoroutinesApi::class)
private fun justSavedFlow(stateSaved: Flow<Unit>): Flow<Boolean> {
    return stateSaved.transformLatest {
        emit(true)
        delay(SAVED_MOOD_MS)
        emit(false)
    }.onStart { emit(false) }
}

private fun batteryLowFlow(context: Context): Flow<Boolean> = callbackFlow {
    val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            trySend(isBatteryLow(intent))
        }
    }
    val current = ContextCompat.registerReceiver(context, receiver, IntentFilter(Intent.ACTION_BATTERY_CHANGED), ContextCompat.RECEIVER_NOT_EXPORTED)
    trySend(current != null && isBatteryLow(current))
    awaitClose { context.unregisterReceiver(receiver) }
}.distinctUntilChanged()

private fun isBatteryLow(intent: Intent): Boolean {
    val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1)
    val scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, -1)
    val isCharging = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1) == BatteryManager.BATTERY_STATUS_CHARGING
    return level >= 0 && scale > 0 && level * 100 <= LOW_BATTERY_PERCENT * scale && !isCharging
}
