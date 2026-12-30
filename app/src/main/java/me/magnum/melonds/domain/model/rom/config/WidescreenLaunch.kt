package me.magnum.melonds.domain.model.rom.config

import me.magnum.melonds.domain.model.MAX_WIDE_VIEW_MARGIN
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.camera.WideCamera
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.layout.UILayout
import java.util.UUID
import kotlin.math.ceil

/** How widescreen starts for a session; [isWideSession] is fixed at launch and the width follows the layout. */
data class WidescreenLaunch(
    val automaticViewWidth: Int,
    val wideLayoutId: UUID?,
    val viewWidth: Int,
    val cameraMaxWidth: Int = 0,
    val cameraReturnsToCenter: Boolean = true,
    val cameraZoomsInOnText: Boolean = true,
) {

    val isWideSession get() = automaticViewWidth > 0

    val isCameraOn get() = isWideSession && cameraMaxWidth > 0

    /** The widest the core renders at for a layout shown at [showWidth]; above [showWidth] the camera can zoom out. */
    fun getMaxRenderWidth(showWidth: Int): Int {
        return if (isCameraOn && showWidth > 0) maxOf(showWidth, cameraMaxWidth) else showWidth
    }

    /** Whether a layout shown at [showWidth] has a camera: with room to zoom out, or a wide one, which looks around without it too. */
    fun hasCamera(showWidth: Int): Boolean {
        return isCameraOn && (showWidth > SCREEN_WIDTH || getMaxRenderWidth(showWidth) > showWidth)
    }

    /** The width the core renders at for player zoom [zoom], rounded up to the next hotkey step. */
    fun getRenderWidth(showWidth: Int, zoom: Float): Int {
        val maxWidth = getMaxRenderWidth(showWidth)
        if (maxWidth <= showWidth) {
            return showWidth
        }
        val renderZoom = WideCamera.getRenderZoom(zoom, maxWidth / showWidth.toFloat())
        // Less a little, so a step that lands on a column exactly isn't rounded up by float error
        val width = ceil(showWidth * renderZoom - 0.01f).toInt()
        return (width + (width and 1)).coerceIn(showWidth, maxWidth)
    }

    /** The camera's margin: 3D rows above and below the top screen, ceil(96 * (Wr / Wd - 1)) up to the cap. */
    fun getRenderMargin(showWidth: Int, zoom: Float): Int {
        val renderWidth = getRenderWidth(showWidth, zoom)
        if (!isCameraOn || showWidth <= SCREEN_WIDTH || renderWidth <= showWidth) {
            return 0
        }
        // In whole numbers, so a ratio that lands on a row exactly isn't rounded up by float error
        val halfHeight = SCREEN_HEIGHT / 2
        val margin = (halfHeight * (renderWidth - showWidth) + showWidth - 1) / showWidth
        return margin.coerceAtMost(MAX_WIDE_VIEW_MARGIN)
    }

    /** Width for the shown variant [layout]: its ratio, 0 for an unwide variant of a wide layout, else the Mods tab's. */
    fun getViewWidth(layoutConfiguration: LayoutConfiguration, layout: UILayout): Int {
        if (!isWideSession) {
            return 0
        }
        val wideAspect = layout.wideAspect
        return when {
            wideAspect != null -> wideAspect.viewWidth
            layoutConfiguration.isWide -> 0
            else -> automaticViewWidth
        }
    }

    companion object {
        val OFF = WidescreenLaunch(0, null, 0)

        /** Resolves the launch from the Mods config, the picked wide layout, the renderer and the global default. */
        fun resolve(mods: RomModsConfig, wideLayout: LayoutConfiguration?, isWideRenderer: Boolean, defaultAspect: WidescreenAspect?): WidescreenLaunch {
            val automaticWidth = mods.getEffectiveWideViewWidth(defaultAspect)
            if (!isWideRenderer || automaticWidth == null) {
                return OFF
            }

            val pickedLayout = wideLayout?.takeIf { it.id != null && it.id == mods.wideLayoutId && it.isWide }
            val cameraMaxWidth = if (mods.wideCamera) mods.validWideCameraMaxWidth else 0
            return if (pickedLayout != null) {
                val viewWidth = pickedLayout.commonWideAspect?.viewWidth ?: automaticWidth
                WidescreenLaunch(automaticWidth, pickedLayout.id, viewWidth, cameraMaxWidth, mods.wideCameraReturnToCenter, mods.wideCameraZoomOnText)
            } else {
                WidescreenLaunch(automaticWidth, null, automaticWidth, cameraMaxWidth, mods.wideCameraReturnToCenter, mods.wideCameraZoomOnText)
            }
        }
    }
}
