package me.magnum.melonds.impl.diagnostics

import android.util.Log
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.EmulatorConfiguration
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomGbaSlotConfig
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.utils.supportsJit

/**
 * Markers and configuration dumps for the debug log; nothing here runs while it's off, and nothing private (paths, firmware identity, RA account)
 * is logged.
 */
object DebugLog {
    const val TAG = LogTags.DEBUG

    @Volatile
    var isEnabled = false
        private set

    // debug.melonade.logaserror (see [info]), set at each game start
    @Volatile
    private var isLogAsError = false

    /**
     * Reads debug.melonade.logaserror for the game that's starting, after [DebugSwitches.setCurrent].
     */
    fun readLogAsError() {
        isLogAsError = DebugSwitches.readInt("logaserror", 0) == 1
    }

    /**
     * Log.i for the diagnostic lines under a melonade* [tag] (and the debug log recorder's stop marker), or at ERROR priority with the same tag and text while debug.melonade.logaserror is
     * on, for a logd that keeps only errors (the Retroid Pocket Duo's user build).
     */
    fun info(tag: String, message: String) {
        Log.println(if (isLogAsError) Log.ERROR else Log.INFO, tag, message)
    }

    /**
     * Log.w for the lines under a melonade* [tag], at ERROR priority while debug.melonade.logaserror is on, as [info].
     */
    fun warn(tag: String, message: String, throwable: Throwable? = null) {
        when {
            throwable == null && isLogAsError -> Log.e(tag, message)
            throwable == null -> Log.w(tag, message)
            isLogAsError -> Log.e(tag, message, throwable)
            else -> Log.w(tag, message, throwable)
        }
    }

    /**
     * Turns the markers and the native side (core messages, CPU heartbeat) on or off.
     */
    fun setEnabled(enabled: Boolean) {
        isEnabled = enabled
        MelonEmulator.setDebugLogEnabled(enabled)
        if (enabled) {
            synchronized(currentStates) {
                currentStates.forEach { (key, value) -> info(TAG, "$key: $value") }
            }
        }
    }

    /**
     * Logs a marker, such as a save state load or a pause; the message is only built while the debug log is on.
     */
    inline fun event(message: () -> String) {
        if (isEnabled) {
            info(TAG, message())
        }
    }

    // Last value reported through stateChange() for each key, kept while the debug log is off so that a new recording starts with them
    private val currentStates = LinkedHashMap<String, String>()

    /**
     * Logs "[key]: [value]" and returns true if [value] differs from the last value for [key]; call it through
     * [PerformanceLogger.logStateChange] so that both logs see every change.
     */
    fun stateChange(key: String, value: String): Boolean {
        synchronized(currentStates) {
            if (currentStates.put(key, value) == value) {
                return false
            }
            if (isEnabled) {
                info(TAG, "$key: $value")
            }
            return true
        }
    }

    /**
     * The last value reported for each key, in the order the keys were first reported.
     */
    fun currentStates(): Map<String, String> {
        synchronized(currentStates) {
            return LinkedHashMap(currentStates)
        }
    }

    /**
     * Logs everything in [configuration] that affects emulation plus the settings read elsewhere, one line per value; [cheatCount] is null when
     * unchanged.
     */
    fun logConfiguration(reason: String, rom: Rom?, configuration: EmulatorConfiguration, cheatCount: Int?, settingsRepository: SettingsRepository) {
        if (!isEnabled) {
            return
        }

        val lines = mutableListOf<Pair<String, Any?>>()
        if (rom != null) {
            lines.add("rom_name" to rom.name)
            lines.add("rom_file" to rom.fileName)
            lines.add("rom_ra_hash" to rom.retroAchievementsHash)
            lines.add("rom_dsiware" to rom.isDsiWareTitle)
            lines.add("rom_console_override" to rom.config.runtimeConsoleType.name)
            lines.add("rom_mic_override" to rom.config.runtimeMicSource.name)
            // Class names are obfuscated in release builds, so the slot types are spelled out
            val gbaSlot = when (rom.config.gbaSlotConfig) {
                RomGbaSlotConfig.None -> "none"
                is RomGbaSlotConfig.GbaRom -> "gba_rom"
                RomGbaSlotConfig.MemoryExpansion -> "memory_expansion"
                RomGbaSlotConfig.RumblePak -> "rumble_pak"
                RomGbaSlotConfig.MotionPakHomebrew -> "motion_pak_homebrew"
                RomGbaSlotConfig.MotionPakRetail -> "motion_pak_retail"
            }
            lines.add("rom_gba_slot" to gbaSlot)
        } else {
            lines.add("firmware_boot" to configuration.consoleType.name)
        }

        fun found(uri: Any?) = if (uri != null) "found" else "missing"

        lines.add("console_type" to configuration.consoleType.name)
        if (configuration.useCustomBios || configuration.consoleType == ConsoleType.DSi) {
            lines.add("bios" to "custom files")
            if (configuration.consoleType == ConsoleType.DS) {
                lines.add("ds_bios7" to found(configuration.dsBios7Uri))
                lines.add("ds_bios9" to found(configuration.dsBios9Uri))
                lines.add("ds_firmware" to found(configuration.dsFirmwareUri))
            } else {
                lines.add("dsi_bios7" to found(configuration.dsiBios7Uri))
                lines.add("dsi_bios9" to found(configuration.dsiBios9Uri))
                lines.add("dsi_firmware" to found(configuration.dsiFirmwareUri))
                lines.add("dsi_nand" to found(configuration.dsiNandUri))
            }
        } else {
            lines.add("bios" to "built-in FreeBIOS and generated firmware")
        }
        lines.add("show_boot_screen" to configuration.showBootScreen)
        lines.add("firmware_language" to configuration.firmwareConfiguration.language)
        lines.add("firmware_randomize_mac" to configuration.firmwareConfiguration.randomizeMacAddress)

        lines.add("device_64bit" to supportsJit())
        // The launched configuration copies these from the settings repository, so they're the values the performance log reports too
        lines.addAll(DiagnosticsInfo.settings(configuration.rendererConfiguration, settingsRepository))

        lines.add("volume" to configuration.volume)
        lines.add("audio_interpolation" to configuration.audioInterpolation.name)
        lines.add("audio_bitrate" to configuration.audioBitrate.name)
        lines.add("audio_latency" to configuration.audioLatency.name)
        lines.add("mute_fast_forward_audio" to configuration.muteFastForwardAudio)
        lines.add("mic_source" to configuration.micSource.name)

        lines.add("sync_rtc_to_device" to configuration.syncRtcToDevice)
        lines.add("lua_drawings_in_screenshots" to configuration.luaDrawingsInScreenshots)
        lines.add("wide_view_width" to configuration.wideViewWidth)
        lines.add("wide_view_margin" to configuration.wideViewMargin)
        lines.add("rewind_period_s" to configuration.rewindPeriodSeconds)
        lines.add("rewind_window_s" to configuration.rewindWindowSeconds)
        lines.add("cheats_enabled" to settingsRepository.areCheatsEnabled())
        if (cheatCount != null) {
            lines.add("active_cheats" to cheatCount)
        }

        lines.add("retroachievements_hardcore" to settingsRepository.isRetroAchievementsHardcoreEnabled())

        info(TAG, "--- $reason ---")
        lines.forEach { (key, value) ->
            info(TAG, "config $key=$value")
        }
    }
}
