package me.magnum.melonds.extensions

import android.Manifest
import android.app.KeyguardManager
import android.content.Context
import android.content.pm.PackageManager
import android.os.PowerManager
import androidx.annotation.RequiresApi
import androidx.core.content.ContextCompat
import androidx.core.content.getSystemService
import me.magnum.melonds.impl.layout.GbaScreenPlacement

@RequiresApi(33)
fun Context.isNotificationPermissionGranted(): Boolean {
    return ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED
}

fun Context.isMicrophonePermissionGranted(): Boolean {
    return ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
}

fun Context.isSustainedPerformanceModeAvailable(): Boolean {
    val powerManager = this.getSystemService(Context.POWER_SERVICE) as PowerManager
    return powerManager.isSustainedPerformanceModeSupported
}

/** Whether the player can use the apps now: the device is awake and its lock screen is not up. */
fun Context.isDeviceInUse(): Boolean {
    val isInteractive = getSystemService<PowerManager>()?.isInteractive == true
    return GbaScreenPlacement.isDeviceInUse(isInteractive, isLocked = getSystemService<KeyguardManager>()?.isKeyguardLocked == true)
}