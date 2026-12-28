package me.magnum.melonds.impl.emulator

import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.emulator.EmulatorEvent
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift
import me.magnum.melonds.domain.model.retroachievements.RAEvent
import java.nio.ByteBuffer

/** Reads the native events' payloads, in the layouts in docs/code-notes.md; no state, so any thread can call it. */
internal object EmulatorEventDecoder {

    /** The achievement event in [data], or null for an event type that isn't one. */
    fun decodeAchievementEvent(type: EmulatorEventType, data: ByteBuffer): RAEvent? {
        return when (type) {
            EmulatorEventType.EventRAAchievementPrimed -> RAEvent.OnAchievementPrimed(data.getLong())
            EmulatorEventType.EventRAAchievementTriggered -> RAEvent.OnAchievementTriggered(data.getLong())
            EmulatorEventType.EventRAAchievementUnprimed -> RAEvent.OnAchievementUnPrimed(data.getLong())
            EmulatorEventType.EventRAAchievementProgressUpdated -> RAEvent.OnAchievementProgressUpdated(
                achievementId = data.getLong(),
                current = data.getInt(),
                target = data.getInt(),
                progress = String(ByteArray(data.getInt()).apply { data.get(this) }),
            )
            EmulatorEventType.EventRALeaderboardAttemptStarted -> RAEvent.OnLeaderboardAttemptStarted(data.getLong())
            EmulatorEventType.EventRALeaderboardAttemptUpdated -> RAEvent.OnLeaderboardAttemptUpdated(
                leaderboardId = data.getLong(),
                formattedValue = String(ByteArray(data.getInt()).apply { data.get(this) }),
            )
            EmulatorEventType.EventRALeaderboardAttemptCanceled -> RAEvent.OnLeaderboardAttemptCancelled(data.getLong())
            EmulatorEventType.EventRALeaderboardAttemptCompleted -> RAEvent.OnLeaderboardAttemptCompleted(
                leaderboardId = data.getLong(),
                value = data.getInt(),
                formattedValue = String(ByteArray(data.getInt()).apply { data.get(this) }),
            )
            else -> null
        }
    }

    /** The emulator event in [data], or null for an achievement event, an event the manager handles itself, or an unknown stop reason. */
    fun decodeEmulatorEvent(type: EmulatorEventType, data: ByteBuffer): EmulatorEvent? {
        return when (type) {
            EmulatorEventType.EventRumbleStart -> EmulatorEvent.RumbleStart(data.getInt())
            EmulatorEventType.EventRumbleStop -> EmulatorEvent.RumbleStop
            EmulatorEventType.EventEmulatorStop -> getStopReason(data.getInt())?.let { EmulatorEvent.Stop(it) }
            EmulatorEventType.EventVulkanFailed -> {
                val wasRunning = data.getInt() != 0
                EmulatorEvent.VulkanFailed(wasRunning, if (data.getInt() != 0) VideoRenderer.OPENGL else VideoRenderer.SOFTWARE)
            }
            EmulatorEventType.EventSaveFinishing -> EmulatorEvent.SaveFinishing
            EmulatorEventType.EventPlayingWithOthersChanged -> EmulatorEvent.PlayingWithOthersChanged(data.getInt() != 0)
            EmulatorEventType.EventRAAchievementPrimed,
            EmulatorEventType.EventRAAchievementTriggered,
            EmulatorEventType.EventRAAchievementUnprimed,
            EmulatorEventType.EventRAAchievementProgressUpdated,
            EmulatorEventType.EventRALeaderboardAttemptStarted,
            EmulatorEventType.EventRALeaderboardAttemptUpdated,
            EmulatorEventType.EventRALeaderboardAttemptCanceled,
            EmulatorEventType.EventRALeaderboardAttemptCompleted,
            EmulatorEventType.EventLuaScriptStopped,
            EmulatorEventType.EventLuaDataSaved,
            EmulatorEventType.EventMultiplayerSessionChanged -> null
            EmulatorEventType.EventLuaSwapScreens -> {
                val scriptId = data.getInt()
                EmulatorEvent.LuaSwapScreens(scriptId, data.getInt() != 0)
            }
            EmulatorEventType.EventLuaShowControls -> {
                val scriptId = data.getInt()
                EmulatorEvent.LuaShowControls(scriptId, data.getInt() != 0)
            }
            EmulatorEventType.EventLuaFastForward -> {
                val scriptId = data.getInt()
                EmulatorEvent.LuaFastForward(scriptId, data.getInt() != 0)
            }
            EmulatorEventType.EventLuaSetLayout -> {
                val scriptId = data.getInt()
                val key = String(ByteArray(data.getInt()).apply { data.get(this) })
                EmulatorEvent.LuaSetLayout(scriptId, key.ifEmpty { null })
            }
            EmulatorEventType.EventLuaStateLoaded -> EmulatorEvent.LuaStateLoaded
            EmulatorEventType.EventLuaTiltShift -> {
                val scriptId = data.getInt()
                val tiltShift = TiltShift(
                    top = data.getFloat(),
                    bottom = data.getFloat(),
                    center = data.getFloat(),
                    width = data.getFloat(),
                    radius = data.getFloat(),
                    saturation = data.getFloat(),
                    contrast = data.getFloat(),
                    // Negative when the script didn't pass it
                    color = data.getFloat().takeIf { it >= 0f },
                )
                EmulatorEvent.LuaTiltShift(scriptId, tiltShift)
            }
            EmulatorEventType.EventLuaWideCamera -> {
                val scriptId = data.getInt()
                val zoom = data.getFloat().takeIf { it > 0f }
                val hasPan = data.getInt() != 0
                val pan = data.getFloat().takeIf { hasPan }
                val holdNative = data.getInt() != 0
                val hasPanY = data.getInt() != 0
                val panY = data.getFloat().takeIf { hasPanY }
                val request = WideCameraRequest(zoom = zoom, pan = pan, holdNative = holdNative, panY = panY)
                EmulatorEvent.LuaWideCamera(scriptId, request)
            }
            EmulatorEventType.EventLuaBloom -> {
                val scriptId = data.getInt()
                val bloom = Bloom(
                    strength = data.getFloat(),
                    threshold = data.getFloat(),
                    radius = data.getFloat(),
                    vignette = data.getFloat(),
                    vignetteSize = data.getFloat(),
                    onlyThreeD = data.getInt() != 0,
                    haze = data.getFloat(),
                    hazeColor = data.getInt(),
                    hazeStart = data.getFloat(),
                    hazeFalloff = data.getFloat(),
                    lights = data.getInt() != 0,
                    lightThreshold = data.getFloat(),
                    lightStrength = data.getFloat(),
                )
                EmulatorEvent.LuaBloom(scriptId, bloom)
            }
            EmulatorEventType.EventLuaDepthOfField -> {
                val scriptId = data.getInt()
                val depthOfField = DepthOfField(
                    strength = data.getFloat(),
                    radius = data.getFloat(),
                    focusX = data.getFloat(),
                    focusY = data.getFloat(),
                    focusDepth = data.getFloat(),
                    range = data.getFloat(),
                    falloff = data.getFloat(),
                )
                EmulatorEvent.LuaDepthOfField(scriptId, depthOfField)
            }
            EmulatorEventType.EventLuaShade -> {
                val scriptId = data.getInt()
                val shade = Shade(
                    strength = data.getFloat(),
                    radius = data.getFloat(),
                    range = data.getFloat(),
                    color = data.getInt(),
                )
                EmulatorEvent.LuaShade(scriptId, shade)
            }
            EmulatorEventType.EventLuaSun -> {
                val scriptId = data.getInt()
                val sun = Sun(
                    strength = data.getFloat(),
                    directionX = data.getFloat(),
                    directionY = data.getFloat(),
                    directionZ = data.getFloat(),
                    upX = data.getFloat(),
                    upY = data.getFloat(),
                    upZ = data.getFloat(),
                    length = data.getFloat(),
                    steps = data.getInt(),
                    bias = data.getFloat(),
                    softness = data.getFloat(),
                    color = data.getInt(),
                    near = data.getFloat(),
                )
                EmulatorEvent.LuaSun(scriptId, sun)
            }
        }
    }

    private fun getStopReason(internalReason: Int): EmulatorEvent.Stop.Reason? {
        return when (internalReason) {
            GBAModeNotSupported -> EmulatorEvent.Stop.Reason.GBAModeNotSupported
            BadExceptionRegion -> EmulatorEvent.Stop.Reason.BadExceptionRegion
            PowerOff -> EmulatorEvent.Stop.Reason.PowerOff
            else -> null
        }
    }

    // The stop reason values, as in the core's melonDS::Platform::StopReason
    private const val GBAModeNotSupported = 2
    private const val BadExceptionRegion = 3
    private const val PowerOff = 4
}
