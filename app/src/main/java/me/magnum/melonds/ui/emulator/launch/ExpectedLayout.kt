package me.magnum.melonds.ui.emulator.launch

import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import me.magnum.melonds.domain.model.GBA_SCREEN_HEIGHT
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.camera.GbaExpandView
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.ScreensDrawing
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.getOneScreenDrawing
import me.magnum.melonds.domain.model.layout.getScreensDrawing
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.ui.emulator.pause.clipToSurface

/** The layout a started game will be shown in, from its settings alone; [viewWidth] is in DS pixels, 0 for the normal width. */
data class ExpectedLayout(
    val layout: UILayout,
    /** In its place while [softInputBehaviour] hides the game's on-screen buttons. */
    val layoutWithoutButtons: UILayout,
    val softInputBehaviour: SoftInputBehaviour,
    val isWideLayout: Boolean,
    val viewWidth: Int,
    val areScreensSwapped: Boolean,
    val hasSecondDisplay: Boolean,
    /** Whether EXPAND gives a GBA game's picture the shape of the layout's screen. */
    val isGbaExpanded: Boolean = false,
)

/** The layout's screen for a GBA game, the one box on whichever display has it, or null when it shows none. */
internal val UILayout.gbaScreenRect: Rect?
    get() = listOf(mainScreenLayout, secondaryScreenLayout).firstNotNullOfOrNull { it.rectOf(LayoutComponent.TOP_SCREEN) }

private fun ScreenLayout.rectOf(component: LayoutComponent): Rect? = components?.firstOrNull { it.component == component }?.rect

/** Where a game will show its screens, the DS's top one first, as the views and DSRenderer place them; none while a surface has no size or the displays are not the layout's, and [second] is null without a second one. */
internal fun ExpectedLayout.areas(system: RomSystem, areButtonsHidden: Boolean, main: IntSize, second: IntSize?): List<LaunchArea> {
    if (hasSecondDisplay != (second != null) || listOfNotNull(main, second).any { it.width <= 0 || it.height <= 0 }) return emptyList()
    val shown = if (areButtonsHidden) layoutWithoutButtons else layout
    val displays = listOfNotNull(
        Triple(LaunchDisplay.MAIN, main, drawing(shown.mainScreenLayout, system, main.width)),
        second?.let { Triple(LaunchDisplay.SECOND, it, drawing(shown.secondaryScreenLayout, system, it.width)) },
    )
    fun area(pick: (ScreensDrawing) -> Rect?): LaunchArea? = displays.firstNotNullOfOrNull { (display, size, drawing) ->
        pick(drawing)?.let { clipToSurface(it, size.width, size.height) }?.let { LaunchArea(display, IntRect(it.x, it.y, it.right, it.bottom)) }
    }
    return listOfNotNull(area { it.topScreen?.drawRect }, area { it.bottomScreen?.drawRect })
}

private fun ExpectedLayout.drawing(screenLayout: ScreenLayout, system: RomSystem, surfaceWidth: Int): ScreensDrawing {
    val top = screenLayout.rectOf(LayoutComponent.TOP_SCREEN)
    val bottom = screenLayout.rectOf(LayoutComponent.BOTTOM_SCREEN)
    if (system == RomSystem.GBA) {
        val view = if (isGbaExpanded && top != null) GbaExpandView.forBox(top.width, top.height) else GbaExpandView()
        return getOneScreenDrawing(top, view.showWidth, GBA_SCREEN_HEIGHT, view.getMargins(zoom = 1f).rows)
    }
    return getScreensDrawing(
        topScreenRect = if (areScreensSwapped) bottom else top,
        bottomScreenRect = if (areScreensSwapped) top else bottom,
        frameWidth = maxOf(viewWidth, SCREEN_WIDTH),
        isWideLayout = isWideLayout,
        areScreensSwapped = areScreensSwapped,
        surfaceWidth = surfaceWidth.toFloat(),
    )
}
