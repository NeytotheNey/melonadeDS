package me.magnum.melonds.ui.emulator.launch

import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.ScreensDrawing
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.getOneScreenDrawing
import me.magnum.melonds.domain.model.layout.getScreensDrawing
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.emulator.pause.clipToSurface

/** The [layout] a loading game will be shown in, [viewWidth] DS pixels wide or 0 for the normal width. */
data class ExpectedLayout(val layout: UILayout, val isWideLayout: Boolean, val viewWidth: Int)

/** Where a game will show its screens in this layout, the DS's top one first, as the views and DSRenderer place them; [second] is null without a second display. */
internal fun ExpectedLayout.areas(system: RomSystem, areScreensSwapped: Boolean, main: IntSize, second: IntSize?): List<LaunchArea> {
    val displays = listOfNotNull(
        Triple(LaunchDisplay.MAIN, main, drawing(layout.mainScreenLayout, system, areScreensSwapped, main.width)),
        second?.let { Triple(LaunchDisplay.SECOND, it, drawing(layout.secondaryScreenLayout, system, areScreensSwapped, it.width)) },
    )
    fun area(pick: (ScreensDrawing) -> Rect?): LaunchArea? = displays.firstNotNullOfOrNull { (display, size, drawing) ->
        pick(drawing)?.let { clipToSurface(it, size.width, size.height) }?.let { LaunchArea(display, IntRect(it.x, it.y, it.right, it.bottom)) }
    }
    return listOfNotNull(area { it.topScreen?.drawRect }, area { it.bottomScreen?.drawRect })
}

private fun ExpectedLayout.drawing(screenLayout: ScreenLayout, system: RomSystem, areScreensSwapped: Boolean, surfaceWidth: Int): ScreensDrawing {
    fun rectOf(component: LayoutComponent): Rect? = screenLayout.components?.firstOrNull { it.component == component }?.rect
    val top = rectOf(LayoutComponent.TOP_SCREEN)
    val bottom = rectOf(LayoutComponent.BOTTOM_SCREEN)
    if (system == RomSystem.GBA) return getOneScreenDrawing(top, GBA_SCREEN_WIDTH, GBA_SCREEN_HEIGHT)
    return getScreensDrawing(
        topScreenRect = if (areScreensSwapped) bottom else top,
        bottomScreenRect = if (areScreensSwapped) top else bottom,
        frameWidth = maxOf(viewWidth, SCREEN_WIDTH),
        isWideLayout = isWideLayout,
        areScreensSwapped = areScreensSwapped,
        surfaceWidth = surfaceWidth.toFloat(),
    )
}
