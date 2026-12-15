package me.magnum.melonds.ui.emulator.model

import me.magnum.melonds.common.opengl.ScreenColors
import me.magnum.melonds.domain.model.VideoFiltering

data class RuntimeRendererConfiguration(
    val videoFiltering: VideoFiltering,
    val deband: Boolean,
    val screenColors: ScreenColors,
    val screenShadow: Boolean,
    val resolutionScaling: Int,
)