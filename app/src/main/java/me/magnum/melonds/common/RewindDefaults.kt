package me.magnum.melonds.common

import android.app.ActivityManager
import android.content.Context
import androidx.core.content.getSystemService

// A phone sold with 6 GB reports a little less than 6 GB
private const val LOW_MEMORY_LIMIT_BYTES = 6_500_000_000L

/**
 * The default rewind length in steps of 10 seconds. At the default save period of 10 seconds and about 8 MB per
 * DS-mode state, 7 steps hold about 56 MB and 15 steps about 120 MB.
 */
fun defaultRewindWindowSteps(context: Context): Int {
    val memoryInfo = ActivityManager.MemoryInfo()
    val activityManager = context.getSystemService<ActivityManager>() ?: return 7
    activityManager.getMemoryInfo(memoryInfo)
    return if (memoryInfo.totalMem < LOW_MEMORY_LIMIT_BYTES) 7 else 15
}
