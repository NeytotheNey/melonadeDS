package me.magnum.melonds.domain.model.emulator

import me.magnum.melonds.domain.model.VideoRenderer
import me.magnum.melonds.domain.model.camera.WideCameraRequest
import me.magnum.melonds.domain.model.render.Bloom
import me.magnum.melonds.domain.model.render.DepthOfField
import me.magnum.melonds.domain.model.render.Shade
import me.magnum.melonds.domain.model.render.Sun
import me.magnum.melonds.domain.model.render.TiltShift

sealed class EmulatorEvent {
    data class RumbleStart(val duration: Int) : EmulatorEvent()
    data object RumbleStop : EmulatorEvent()
    // Vulkan didn't start, or failed after it drew (wasRunning); fallback draws the game now, software only if OpenGL failed too
    data class VulkanFailed(val wasRunning: Boolean, val fallback: VideoRenderer) : EmulatorEvent()
    // A save's file can't be written, and the save writer tries again
    data object SaveWriteFailed : EmulatorEvent()
    // A load, a rewind, a reset or an exit waits for the game to finish its save
    data object SaveFinishing : EmulatorEvent()
    // Multiplayer or online play started or ended
    data class PlayingWithOthersChanged(val isPlaying: Boolean) : EmulatorEvent()
    // scriptId is the script's position in the list sent at launch
    data class LuaScriptStopped(val scriptId: Int, val scriptName: String, val error: String) : EmulatorEvent()
    data class LuaSwapScreens(val scriptId: Int, val swapped: Boolean) : EmulatorEvent()
    data class LuaShowControls(val scriptId: Int, val visible: Boolean) : EmulatorEvent()
    data class LuaFastForward(val scriptId: Int, val enabled: Boolean) : EmulatorEvent()
    // optionKey names one of the script's layout options, or is null for the player's layout
    data class LuaSetLayout(val scriptId: Int, val optionKey: String?) : EmulatorEvent()
    data class LuaTiltShift(val scriptId: Int, val tiltShift: TiltShift) : EmulatorEvent()
    data class LuaBloom(val scriptId: Int, val bloom: Bloom) : EmulatorEvent()
    data class LuaDepthOfField(val scriptId: Int, val depthOfField: DepthOfField) : EmulatorEvent()
    data class LuaShade(val scriptId: Int, val shade: Shade) : EmulatorEvent()
    data class LuaSun(val scriptId: Int, val sun: Sun) : EmulatorEvent()
    data class LuaWideCamera(val scriptId: Int, val request: WideCameraRequest) : EmulatorEvent()
    data object LuaStateLoaded : EmulatorEvent()
    data class Stop(val reason: Reason) : EmulatorEvent() {
        enum class Reason {
            GBAModeNotSupported,
            BadExceptionRegion,
            PowerOff,
        }
    }
}