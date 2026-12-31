package me.magnum.melonds.ui.emulator.cover

import androidx.window.area.WindowAreaCapability
import androidx.window.area.WindowAreaController
import androidx.window.area.WindowAreaInfo
import androidx.window.core.ExperimentalWindowApi
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.flow.flow
import me.magnum.melonds.impl.diagnostics.DebugLog
import javax.inject.Inject
import javax.inject.Singleton

/** Whether an app can show something on the device's cover screen; main thread only. */
@Singleton
class CoverScreenSupport @Inject constructor() {

    /** True once the system has said so, which it does a moment after the first question. */
    var isKnown = false
        private set

    /** Returns true once the system says that it can, now or later (unfolded); waits or returns false on other devices. */
    @OptIn(ExperimentalWindowApi::class)
    suspend fun await(): Boolean {
        if (isKnown) {
            return true
        }
        flow { emitAll(WindowAreaController.getOrCreate().windowAreaInfos) }
            .catch { DebugLog.warn(COVER_MASCOT_TAG, "Could not read the window areas", it) }
            .firstOrNull { areas -> areas.any(::isCoverScreenSupported) } ?: return false
        isKnown = true
        return true
    }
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
