package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.ConsoleType
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.emulator.EmulatorSessionUpdateAction
import me.magnum.melonds.domain.model.retroachievements.GameAchievementData

class EmulatorSession {

    var isRetroAchievementsHardcoreModeEnabled = false
        private set

    private var areRetroAchievementsEnabled = false
    private var sessionHasAchievements = false
    private var sessionType: SessionType? = null

    fun startSession(areRetroAchievementsEnabled: Boolean, isRetroAchievementsHardcoreModeEnabled: Boolean, sessionType: SessionType) {
        this.sessionType = sessionType
        this.areRetroAchievementsEnabled = areRetroAchievementsEnabled && !isGbaSession()
        // Hardcore mode can only be enabled if RetroAchievements are available when the session starts
        this.isRetroAchievementsHardcoreModeEnabled = this.areRetroAchievementsEnabled && isRetroAchievementsHardcoreModeEnabled
    }

    fun reset() {
        areRetroAchievementsEnabled = false
        isRetroAchievementsHardcoreModeEnabled = false
        sessionHasAchievements = false
        sessionType = null
    }

    fun updateRetroAchievementsSettings(areRetroAchievementsAvailable: Boolean, isHardcoreModeEnabled: Boolean): List<EmulatorSessionUpdateAction> {
        val updateActions = mutableListOf<EmulatorSessionUpdateAction>()
        val areRetroAchievementsEnabled = areRetroAchievementsAvailable && !isGbaSession()

        if (this.areRetroAchievementsEnabled != areRetroAchievementsEnabled) {
            if (areRetroAchievementsEnabled) {
                updateActions.add(EmulatorSessionUpdateAction.EnableRetroAchievements)
            } else {
                updateActions.add(EmulatorSessionUpdateAction.DisableRetroAchievements)
            }
            this.areRetroAchievementsEnabled = areRetroAchievementsEnabled
        }

        if (areRetroAchievementsEnabled && this.isRetroAchievementsHardcoreModeEnabled != isHardcoreModeEnabled) {
            // It's not possible to change the hardcore mode setting while the emulator session is running
            updateActions.add(EmulatorSessionUpdateAction.NotifyRetroAchievementsModeSwitch)
        }

        return updateActions
    }

    fun updateRetroAchievementsIntegrationStatus(integrationStatus: GameAchievementData.IntegrationStatus) {
        sessionHasAchievements = integrationStatus == GameAchievementData.IntegrationStatus.ENABLED_FULL
    }

    fun areRetroAchievementsEnabled(): Boolean {
        return areRetroAchievementsEnabled && sessionHasAchievements
    }

    fun areLeaderboardsEnabled(): Boolean {
        // Leaderboards are only enabled in RetroAchievements hardcore mode
        return isRetroAchievementsHardcoreModeEnabled
    }

    // RA hardcore bans save-state loads, cheats and scripting, but not widescreen
    private val isHardcoreActive: Boolean get() = isRetroAchievementsHardcoreModeEnabled && areRetroAchievementsEnabled

    // GBA save states, rewind, cheats, Lua and RetroAchievements come in later steps
    fun isGbaSession(): Boolean = (sessionType as? SessionType.RomSession)?.rom?.system == RomSystem.GBA

    fun areSaveStatesAvailable(): Boolean = !isGbaSession()

    fun areSaveStateLoadsAllowed(): Boolean = !isHardcoreActive && !isGbaSession()

    fun areCheatsEnabled(): Boolean = !isHardcoreActive && !isGbaSession()

    fun areLuaScriptsAllowed(): Boolean = !isHardcoreActive && !isGbaSession()

    fun currentSessionType(): SessionType? {
        return sessionType
    }

    sealed class SessionType {
        data class RomSession(val rom: Rom) : SessionType()
        data class FirmwareSession(val consoleType: ConsoleType) : SessionType()
    }
}