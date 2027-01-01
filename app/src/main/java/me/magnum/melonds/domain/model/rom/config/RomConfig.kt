package me.magnum.melonds.domain.model.rom.config

import java.util.*

data class RomConfig(
    val runtimeConsoleType: RuntimeConsoleType = RuntimeConsoleType.DEFAULT,
    val runtimeMicSource: RuntimeMicSource = RuntimeMicSource.DEFAULT,
    val layoutId: UUID? = null,
    val gbaSlotConfig: RomGbaSlotConfig = RomGbaSlotConfig.None,
    val customName: String? = null,
    val mods: RomModsConfig = RomModsConfig(),
    // Whether the player left the screens swapped by hand, which the game then starts with
    val screensSwapped: Boolean = false,
    // DS mode only: the emulated ARM9 runs at twice its clock, from the game's start
    val doubleArm9Clock: Boolean = false,
    // The key mapping profile, or null for the default mapping; the profile may have been deleted
    val controllerProfileId: UUID? = null,
) {

    /** This launch config with the settings of [newest] that apply during a game: the layout, the key mapping profile and the microphone source. */
    fun withLiveSettingsOf(newest: RomConfig): RomConfig {
        return copy(layoutId = newest.layoutId, controllerProfileId = newest.controllerProfileId, runtimeMicSource = newest.runtimeMicSource)
    }

    companion object {
        fun default() = RomConfig()

        fun forDsiWareTitle(): RomConfig {
            return RomConfig(
                runtimeConsoleType = RuntimeConsoleType.DSi,
                runtimeMicSource = RuntimeMicSource.DEFAULT,
                layoutId = null,
                gbaSlotConfig = RomGbaSlotConfig.None,
                customName = null,
                mods = RomModsConfig(),
            )
        }
    }
}
