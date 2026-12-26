package me.magnum.melonds.ui.emulator.cover

import androidx.window.area.WindowAreaCapability
import androidx.window.area.WindowAreaController
import androidx.window.area.WindowAreaInfo
import androidx.window.core.ExperimentalWindowApi
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.firstOrNull
import me.magnum.melonds.impl.diagnostics.DebugLog

/** Returns true once the system says that an app can show something on the cover screen, now or later (unfolded); waits or returns false on other devices. */
@OptIn(ExperimentalWindowApi::class)
internal suspend fun awaitCoverScreenSupport(): Boolean {
    return WindowAreaController.getOrCreate().windowAreaInfos
        .catch { DebugLog.warn(COVER_MASCOT_TAG, "Could not read the window areas", it) }
        .firstOrNull { areas -> areas.any(::isCoverScreenSupported) } != null
}

@OptIn(ExperimentalWindowApi::class)
private fun isCoverScreenSupported(area: WindowAreaInfo): Boolean {
    val status = area.getCapability(WindowAreaCapability.Operation.OPERATION_PRESENT_ON_AREA).status
    return area.type == WindowAreaInfo.Type.TYPE_REAR_FACING && status in SUPPORTED_STATUSES
}

// A list of the known ones, as the library also has an internal one for unknown
@OptIn(ExperimentalWindowApi::class)
private val SUPPORTED_STATUSES = setOf(
    WindowAreaCapability.Status.WINDOW_AREA_STATUS_UNAVAILABLE,
    WindowAreaCapability.Status.WINDOW_AREA_STATUS_AVAILABLE,
    WindowAreaCapability.Status.WINDOW_AREA_STATUS_ACTIVE,
)
