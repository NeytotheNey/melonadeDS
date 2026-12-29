package me.magnum.melonds.ui.emulator.model

import android.widget.Toast
import androidx.annotation.StringRes
import me.magnum.melonds.R

/** A toast the emulator screen shows: its [message] and its [duration], [Toast.LENGTH_SHORT] or [Toast.LENGTH_LONG]. */
sealed class ToastEvent(@StringRes val message: Int, val duration: Int) {
    data object GbaLoadFailed : ToastEvent(R.string.error_load_gba_rom, Toast.LENGTH_SHORT)
    data object RewindNotEnabled : ToastEvent(R.string.rewind_not_enabled, Toast.LENGTH_SHORT)
    data object RewindNotAvailableWhileRAHardcoreModeEnabled : ToastEvent(R.string.rewind_unavailable_ra_hardcore_enabled, Toast.LENGTH_LONG)
    data object StateSaveFailed : ToastEvent(R.string.failed_save_state, Toast.LENGTH_SHORT)
    data object StateLoadFailed : ToastEvent(R.string.failed_load_state, Toast.LENGTH_SHORT)
    data object StateStateDoesNotExist : ToastEvent(R.string.cant_load_empty_slot, Toast.LENGTH_SHORT)
    data object QuickSaveSuccessful : ToastEvent(R.string.saved, Toast.LENGTH_SHORT)
    data object QuickLoadSuccessful : ToastEvent(R.string.loaded, Toast.LENGTH_SHORT)
    data object CannotUseSaveStatesWhenRAHardcoreIsEnabled : ToastEvent(R.string.save_states_unavailable_ra_hardcore_enabled, Toast.LENGTH_LONG)
    data object CannotSaveStateWhenRunningFirmware : ToastEvent(R.string.save_states_not_supported, Toast.LENGTH_LONG)
    data object CannotLoadStateWhenRunningFirmware : ToastEvent(R.string.save_states_not_supported, Toast.LENGTH_LONG)
    data object CannotSwitchRetroAchievementsMode : ToastEvent(R.string.retro_achievements_relaunch_to_apply_settings, Toast.LENGTH_LONG)
    data object GbaModeNotSupported : ToastEvent(R.string.emulator_stop_gba_mode_unsupported, Toast.LENGTH_SHORT)
    data object NotAvailableWhilePlayingWithOthers : ToastEvent(R.string.multiplayer_not_available, Toast.LENGTH_SHORT)
    data object VulkanFailed : ToastEvent(R.string.vulkan_failed, Toast.LENGTH_LONG)
    data object VulkanAndOpenGlFailed : ToastEvent(R.string.vulkan_and_opengl_failed, Toast.LENGTH_LONG)
    data object SaveWriteFailed : ToastEvent(R.string.save_write_failed, Toast.LENGTH_LONG)
    data object SaveFinishing : ToastEvent(R.string.save_finishing, Toast.LENGTH_SHORT)
    data object InternalError : ToastEvent(R.string.emulator_stop_internal_error, Toast.LENGTH_LONG)
}
