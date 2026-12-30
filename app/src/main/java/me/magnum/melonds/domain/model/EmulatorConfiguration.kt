package me.magnum.melonds.domain.model

import android.net.Uri

data class EmulatorConfiguration(
        val useCustomBios: Boolean,
        val showBootScreen: Boolean,
        val dsBios7Uri: Uri?,
        val dsBios9Uri: Uri?,
        val dsFirmwareUri: Uri?,
        val dsiBios7Uri: Uri?,
        val dsiBios9Uri: Uri?,
        val dsiFirmwareUri: Uri?,
        val dsiNandUri: Uri?,
        val internalDirectory: String,
        // Private storage Android may clear, for the compute renderer's program cache
        val cacheDirectory: String,
        // Where -PnativePgo=generate builds write .profraw files: the external files dir, which adb reads without run-as.
        val pgoDumpDirectory: String? = null,
        val fastForwardSpeedMultiplier: Float,
        // 0 off, 1 auto, 2 or 3 a forced divisor for how often the OpenGL, compute and Vulkan renderers draw the 3D scene.
        val adaptive3DMode: Int,
        // Lowers and raises the 3D scale of the OpenGL and Vulkan renderers with the emulator thread's load (MelonInstance::updateDynamicRes)
        val dynamicResEnabled: Boolean,
        val framePacingVsyncEnabled: Boolean,
        val framePacingBufferEnabled: Boolean,
        val framePacingSmooth30FpsEnabled: Boolean,
        val rewindEnabled: Boolean,
        val rewindPeriodSeconds: Int,
        val rewindWindowSeconds: Int,
        val useJit: Boolean,
        val syncRtcToDevice: Boolean,
        // Puts the Lua scripts' drawings into savestate and rewind pictures
        val luaDrawingsInScreenshots: Boolean,
        // Top-screen 3D view width at launch in DS pixels, or 0; changed in play via EmulatorManager.setWideView, not by config updates
        val wideViewWidth: Int,
        // The WideMelon camera's 3D rows above and below the top screen at launch, or 0; changed with the width.
        val wideViewMargin: Int = 0,
        val consoleType: ConsoleType,
        // DS mode only: the emulated ARM9 at twice its clock; read when the game starts, not by config updates
        val doubleArm9Clock: Boolean = false,
        val soundEnabled: Boolean,
        val muteFastForwardAudio: Boolean,
        val audioInterpolation: AudioInterpolation,
        val audioBitrate: AudioBitrate,
        val volume: Int,
        val audioLatency: AudioLatency,
        val micSource: MicSource,
        val firmwareConfiguration: FirmwareConfiguration,
        val rendererConfiguration: RendererConfiguration
)