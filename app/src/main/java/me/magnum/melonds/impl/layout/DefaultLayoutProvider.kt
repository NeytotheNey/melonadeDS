package me.magnum.melonds.impl.layout

import android.content.Context
import android.os.Build
import android.view.WindowInsets
import android.view.WindowManager
import androidx.core.content.getSystemService
import me.magnum.melonds.domain.model.GBA_ASPECT_RATIO
import me.magnum.melonds.domain.model.GBA_SCREEN_WIDTH
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import me.magnum.melonds.domain.model.consoleAspectRatio
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.ui.Orientation
import kotlin.math.abs
import kotlin.math.min
import kotlin.math.roundToInt

class DefaultLayoutProvider internal constructor(
    private val context: Context,
    // Passed in by the unit test, which has no display metrics
    dpToPixels: (Float) -> Float,
) {
    constructor(context: Context, screenUnitsConverter: ScreenUnitsConverter) : this(context, { screenUnitsConverter.dpToPixels(it) })

    private val builder = DefaultLayoutBuilder(dpToPixels)

    fun buildDefaultLayout(variant: UILayoutVariant): UILayout {
        val width = variant.uiSize.x
        val height = variant.uiSize.y
        val orientation = variant.orientation
        val folds = variant.folds
        val mainDisplay = variant.displays.mainScreenDisplay
        val secondaryDisplay = variant.displays.secondaryScreenDisplay
        val mainDisplayInsets = variant.uiInsets

        val (mainScreenLayout, secondaryScreenLayout) = if (secondaryDisplay != null) {
            val secondaryDisplayInsets = getDisplaySafeInsets(secondaryDisplay)

            // A secondary display comes first: each screen takes one display at maximum size, whatever the orientation or fold.

            // Check if it's a dual-screen device (both displays are built-in) or it's using an external display
            if (mainDisplay.type == LayoutDisplay.Type.BUILT_IN && secondaryDisplay.type == LayoutDisplay.Type.BUILT_IN) {
                // Assume that the default display is always the top one
                if (mainDisplay.isDefaultDisplay) {
                    val secondaryDisplayOrientation = if (secondaryDisplay.width > secondaryDisplay.height) Orientation.LANDSCAPE else Orientation.PORTRAIT
                    val secondaryLayout = when (secondaryDisplayOrientation) {
                        Orientation.PORTRAIT -> builder.buildDefaultPortraitLayout(secondaryDisplay.width, secondaryDisplay.height, secondaryDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                        Orientation.LANDSCAPE -> builder.buildDefaultLandscapeLayout(secondaryDisplay.width, secondaryDisplay.height, secondaryDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                    }
                    builder.buildSingleScreenLayout(width, height, LayoutComponent.TOP_SCREEN) to secondaryLayout
                } else {
                    val mainLayout = when (orientation) {
                        Orientation.PORTRAIT -> builder.buildDefaultPortraitLayout(width, height, mainDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                        Orientation.LANDSCAPE -> builder.buildDefaultLandscapeLayout(width, height, mainDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                    }
                    mainLayout to builder.buildSingleScreenLayout(secondaryDisplay.width, secondaryDisplay.height, LayoutComponent.TOP_SCREEN)
                }
            } else {
                // With an external display, the main display shows the bottom screen and all soft input
                val mainLayout = when (orientation) {
                    Orientation.PORTRAIT -> builder.buildDefaultPortraitLayout(width, height, mainDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                    Orientation.LANDSCAPE -> builder.buildDefaultLandscapeLayout(width, height, mainDisplayInsets, LayoutComponent.BOTTOM_SCREEN)
                }
                mainLayout to builder.buildSingleScreenLayout(secondaryDisplay.width, secondaryDisplay.height, LayoutComponent.TOP_SCREEN)
            }
        } else {
            val mainScreenLayout = when (orientation) {
                Orientation.PORTRAIT -> {
                    if (folds.any { it.orientation == Orientation.LANDSCAPE }) {
                        // Flip-phone layout
                        builder.buildDefaultFoldingPortraitLayout(width, height, folds, mainDisplayInsets)
                    } else {
                        // Plain portrait layout, since a vertical fold has no good portrait layout
                        builder.buildDefaultPortraitLayout(width, height, mainDisplayInsets)
                    }
                }
                Orientation.LANDSCAPE -> {
                    if (folds.any { it.orientation == Orientation.PORTRAIT }) {
                        // Book layout
                        builder.buildDefaultFoldingLandscapeLayout(width, height, folds, mainDisplayInsets)
                    } else if (folds.any { it.orientation == Orientation.LANDSCAPE }) {
                        // Flip-phone layout
                        builder.buildDefaultFoldingPortraitLayout(width, height, folds, mainDisplayInsets)
                    } else {
                        // No fold
                        builder.buildDefaultLandscapeLayout(width, height, mainDisplayInsets)
                    }
                }
            }
            mainScreenLayout to ScreenLayout()
        }

        return UILayout(mainScreenLayout, secondaryScreenLayout)
    }

    /** The built-in GBA layout on the game's display, with no background; [isExpanded] for a game with EXPAND. */
    fun buildDefaultGbaLayout(variant: UILayoutVariant, areGameButtonsHidden: Boolean, isExpanded: Boolean): UILayout {
        // The main layout is for the display the game runs on; a GBA game leaves the other display free
        val mainComponents = builder.buildGbaLayout(variant.uiSize.x, variant.uiSize.y, variant.uiInsets, areGameButtonsHidden, isExpanded).components
        val secondaryComponents = if (variant.displays.secondaryScreenDisplay != null) emptyList<PositionedLayoutComponent>() else null
        return UILayout(ScreenLayout(mainComponents), ScreenLayout(secondaryComponents))
    }

    private fun getDisplaySafeInsets(display: LayoutDisplay): Insets {
        if (!display.isDefaultDisplay) {
            return Insets.Zero
        }

        val windowManager = context.getSystemService<WindowManager>() ?: return Insets.Zero

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val cutoutInsets = windowManager.currentWindowMetrics.windowInsets.getInsets(WindowInsets.Type.displayCutout())
            Insets(cutoutInsets.left, cutoutInsets.top, cutoutInsets.right, cutoutInsets.bottom)
        } else {
            @Suppress("DEPRECATION")
            val displayCutout = windowManager.defaultDisplay.cutout ?: return Insets.Zero
            Insets(displayCutout.safeInsetLeft, displayCutout.safeInsetTop, displayCutout.safeInsetRight, displayCutout.safeInsetBottom)
        }
    }
}

// How many of a GBA game's own columns the buttons may lie over at each side with EXPAND
private const val MAX_COVERED_GAME_COLUMNS = 10

/** Geometry of the default layouts, free of Android for unit tests; sizes are in dp, see [dpToPixels]. */
internal class DefaultLayoutBuilder(private val dpToPixels: (Float) -> Float) {

    fun buildDefaultPortraitLayout(width: Int, height: Int, insets: Insets, singleScreenComponent: LayoutComponent? = null): ScreenLayout {
        require(singleScreenComponent?.isScreen() != false) { "When specifying a single screen component, it must be a screen component" }

        val safeLeft = insets.left
        val safeTop = insets.top
        val safeRight = insets.right
        val safeBottom = insets.bottom
        val safeWidth = width - safeLeft - safeRight
        val safeHeight = height - safeTop - safeBottom

        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()

        var screenWidth = safeWidth
        var screenHeight = (safeWidth / consoleAspectRatio).toInt()

        val screenComponents = if (singleScreenComponent == null) {
            var screenMargin = 0
            if (screenHeight * 2 > safeHeight) {
                screenWidth = (safeHeight / 2 * consoleAspectRatio).toInt()
                screenHeight = safeHeight / 2
                screenMargin = (safeWidth - screenWidth) / 2
            }

            val topScreenView = Rect(safeLeft + screenMargin, safeTop, screenWidth, screenHeight)
            val bottomScreenView = Rect(safeLeft + screenMargin, safeTop + screenHeight, screenWidth, screenHeight)

            arrayOf(
                PositionedLayoutComponent(topScreenView, LayoutComponent.TOP_SCREEN),
                PositionedLayoutComponent(bottomScreenView, LayoutComponent.BOTTOM_SCREEN),
            )
        } else {
            // Align screen to the top of the safe area
            val screenArea = Rect(safeLeft, safeTop, screenWidth, screenHeight)
            arrayOf(PositionedLayoutComponent(screenArea, singleScreenComponent))
        }

        val screensBottom = if (singleScreenComponent == null) safeTop + screenHeight * 2 else safeTop + screenHeight
        // Without room for all buttons below the screens, L, R and the utility buttons align with the top of the bottom screen
        val utilityButtonsTop = if (screensBottom + lrButtonsSize + largeButtonsSize > height) {
            safeTop + screenHeight
        } else {
            screensBottom
        }

        val dpadView = Rect(safeLeft, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)
        val buttonsView = Rect(width - safeRight - largeButtonsSize, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)

        val components = listOf(
            *screenComponents,
            PositionedLayoutComponent(dpadView, LayoutComponent.DPAD),
            PositionedLayoutComponent(buttonsView, LayoutComponent.BUTTONS),
            PositionedLayoutComponent(Rect(safeLeft, utilityButtonsTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
            PositionedLayoutComponent(Rect(width - safeRight - lrButtonsSize, utilityButtonsTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
            PositionedLayoutComponent(Rect(width / 2 - smallButtonsSize - spacing4dp / 2, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
            PositionedLayoutComponent(Rect(width / 2 + spacing4dp / 2, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
        )
        val safeArea = Rect(safeLeft, safeTop, safeWidth, safeHeight)

        return ScreenLayout(components + buildUtilityButtons(safeArea, utilityButtonsTop, lrButtonsSize, smallButtonsSize, spacing4dp, components))
    }

    fun buildDefaultLandscapeLayout(width: Int, height: Int, insets: Insets, singleScreenComponent: LayoutComponent? = null): ScreenLayout {
        require(singleScreenComponent?.isScreen() != false) { "When specifying a single screen component, it must be a screen component" }

        val safeLeft = insets.left
        val safeTop = insets.top
        val safeRight = insets.right
        val safeBottom = insets.bottom
        val safeWidth = width - safeLeft - safeRight
        val safeHeight = height - safeTop - safeBottom

        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()

        val screenComponents = if (singleScreenComponent == null) {
            var topScreenWidth = (safeWidth * 0.66f).roundToInt()
            var topScreenHeight = (topScreenWidth / consoleAspectRatio).toInt()
            if (topScreenHeight > safeHeight) {
                topScreenWidth = (safeHeight * consoleAspectRatio).toInt()
                topScreenHeight = safeHeight
            }

            val topScreenView = Rect(safeLeft, safeTop, topScreenWidth, topScreenHeight)
            val bottomScreenWidth = safeWidth - topScreenWidth
            val bottomScreenHeight = (bottomScreenWidth / consoleAspectRatio).toInt()
            val bottomScreenView = Rect(safeLeft + topScreenWidth, safeTop, bottomScreenWidth, bottomScreenHeight)

            arrayOf(
                PositionedLayoutComponent(topScreenView, LayoutComponent.TOP_SCREEN),
                PositionedLayoutComponent(bottomScreenView, LayoutComponent.BOTTOM_SCREEN),
            )
        } else {
            val screenArea = centerScreenIn(safeWidth, safeHeight)
            val offsetScreen = Rect(screenArea.x + safeLeft, screenArea.y + safeTop, screenArea.width, screenArea.height)
            arrayOf(PositionedLayoutComponent(offsetScreen, singleScreenComponent))
        }

        val dpadView = Rect(safeLeft, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)
        val buttonsView = Rect(width - safeRight - largeButtonsSize, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)

        val components = listOf(
            *screenComponents,
            PositionedLayoutComponent(dpadView, LayoutComponent.DPAD),
            PositionedLayoutComponent(buttonsView, LayoutComponent.BUTTONS),
            PositionedLayoutComponent(Rect(safeLeft, safeTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
            PositionedLayoutComponent(Rect(width - safeRight - lrButtonsSize, safeTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
            PositionedLayoutComponent(Rect((width - spacing4dp) / 2 - smallButtonsSize, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
            PositionedLayoutComponent(Rect((width + spacing4dp) / 2, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
        )
        val safeArea = Rect(safeLeft, safeTop, safeWidth, safeHeight)

        return ScreenLayout(components + buildLandscapeUtilityButtons(safeArea, width / 2, safeTop, lrButtonsSize, smallButtonsSize, spacing4dp, components))
    }

    /** Creates a portrait layout for a horizontal fold, with screens on either side as large as they fit. */
    fun buildDefaultFoldingPortraitLayout(width: Int, height: Int, folds: List<ScreenFold>, insets: Insets): ScreenLayout {
        // Only one fold is supported for now
        val mainFold = folds.first()

        val safeLeft = insets.left
        val safeTop = insets.top
        val safeRight = insets.right
        val safeBottom = insets.bottom
        val safeWidth = width - safeLeft - safeRight

        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()

        var screenWidth = safeWidth
        var screenHeight = (safeWidth / consoleAspectRatio).toInt()
        val topHalfHeight = mainFold.foldBounds.y - safeTop
        val bottomHalfHeight = height - safeBottom - mainFold.foldBounds.bottom
        var screenMargin = 0
        if (screenHeight > topHalfHeight || screenHeight > bottomHalfHeight) {
            val limitingHeight = min(topHalfHeight, bottomHalfHeight)
            screenWidth = (limitingHeight * consoleAspectRatio).toInt()
            screenHeight = limitingHeight
            screenMargin = (safeWidth - screenWidth) / 2
        }

        val topScreenView = Rect(safeLeft + screenMargin, mainFold.foldBounds.y - screenHeight, screenWidth, screenHeight)
        val bottomScreenView = Rect(safeLeft + screenMargin, mainFold.foldBounds.bottom, screenWidth, screenHeight)
        val dpadView = Rect(safeLeft, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)
        val buttonsView = Rect(width - safeRight - largeButtonsSize, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)

        val components = listOf(
            PositionedLayoutComponent(topScreenView, LayoutComponent.TOP_SCREEN),
            PositionedLayoutComponent(bottomScreenView, LayoutComponent.BOTTOM_SCREEN),
            PositionedLayoutComponent(dpadView, LayoutComponent.DPAD),
            PositionedLayoutComponent(buttonsView, LayoutComponent.BUTTONS),
            PositionedLayoutComponent(Rect(safeLeft, mainFold.foldBounds.bottom, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
            PositionedLayoutComponent(Rect(width - safeRight - lrButtonsSize, mainFold.foldBounds.bottom, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
            PositionedLayoutComponent(Rect(width / 2 - smallButtonsSize - spacing4dp / 2, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
            PositionedLayoutComponent(Rect(width / 2 + spacing4dp / 2, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
        )
        val safeArea = Rect(safeLeft, safeTop, safeWidth, height - safeTop - safeBottom)

        return ScreenLayout(components + buildUtilityButtons(safeArea, mainFold.foldBounds.bottom, lrButtonsSize, smallButtonsSize, spacing4dp, components))
    }

    /** Creates a landscape layout for a vertical fold, with screens on either side as large as they fit. */
    fun buildDefaultFoldingLandscapeLayout(width: Int, height: Int, folds: List<ScreenFold>, insets: Insets): ScreenLayout {
        // Only one fold is supported for now
        val mainFold = folds.first()

        val safeLeft = insets.left
        val safeTop = insets.top
        val safeRight = insets.right
        val safeBottom = insets.bottom
        val safeHeight = height - safeTop - safeBottom

        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing8dp = dpToPixels(8f).toInt()

        // Left of the fold and touching it, as big as the screen allows
        var topScreenWidth = mainFold.foldBounds.x - safeLeft
        var topScreenHeight = (topScreenWidth / consoleAspectRatio).toInt()
        if (topScreenHeight > safeHeight) {
            topScreenHeight = safeHeight
            topScreenWidth = (safeHeight * consoleAspectRatio).toInt()
        }

        // Right of the fold and touching it, as big as the screen allows
        var bottomScreenWidth = width - safeRight - mainFold.foldBounds.right
        var bottomScreenHeight = (bottomScreenWidth / consoleAspectRatio).toInt()
        if (bottomScreenHeight > safeHeight) {
            bottomScreenHeight = safeHeight
            bottomScreenWidth = (safeHeight * consoleAspectRatio).toInt()
        }

        // Check if the screens are small enough to be positioned under the L/R buttons
        val screenYPos = if (topScreenHeight < (safeHeight - lrButtonsSize - spacing8dp) && bottomScreenHeight < (safeHeight - lrButtonsSize - spacing8dp)) {
            safeTop + lrButtonsSize + spacing8dp
        } else {
            safeTop
        }

        val topScreenView = Rect(mainFold.foldBounds.x - topScreenWidth, screenYPos, topScreenWidth, topScreenHeight)
        val bottomScreenView = Rect(mainFold.foldBounds.right, screenYPos, bottomScreenWidth, bottomScreenHeight)
        val dpadView = Rect(safeLeft, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)
        val buttonsView = Rect(width - safeRight - largeButtonsSize, height - safeBottom - largeButtonsSize, largeButtonsSize, largeButtonsSize)

        return ScreenLayout(
            listOf(
                PositionedLayoutComponent(topScreenView, LayoutComponent.TOP_SCREEN),
                PositionedLayoutComponent(bottomScreenView, LayoutComponent.BOTTOM_SCREEN),
                PositionedLayoutComponent(dpadView, LayoutComponent.DPAD),
                PositionedLayoutComponent(buttonsView, LayoutComponent.BUTTONS),
                PositionedLayoutComponent(Rect(safeLeft, safeTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
                PositionedLayoutComponent(Rect(width - safeRight - lrButtonsSize, safeTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.x - smallButtonsSize - spacing8dp, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.right + spacing8dp, height - safeBottom - smallButtonsSize, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
                // Three buttons on each side of the fold, which with L or R needs the 202dp per side any foldable's inner screen has
                PositionedLayoutComponent(Rect(mainFold.foldBounds.x - smallButtonsSize * 3 - spacing8dp * 3, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SWAP_SCREENS),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.x - smallButtonsSize * 2 - spacing8dp * 2, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_HINGE),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.x - smallButtonsSize - spacing8dp, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.right + spacing8dp, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_MICROPHONE_TOGGLE),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.right + smallButtonsSize + spacing8dp * 2, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE),
                PositionedLayoutComponent(Rect(mainFold.foldBounds.right + smallButtonsSize * 2 + spacing8dp * 3, safeTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_PAUSE),
            )
        )
    }

    /** One 3:2 GBA screen (as [LayoutComponent.TOP_SCREEN]) with the GBA's buttons off it: buttons below or in side columns, whichever leaves the larger picture; with [areGameButtonsHidden], the largest picture; with [isExpanded], the same buttons and all the room they leave as the screen. */
    fun buildGbaLayout(width: Int, height: Int, insets: Insets, areGameButtonsHidden: Boolean, isExpanded: Boolean = false): ScreenLayout {
        val safeArea = Rect(insets.left, insets.top, width - insets.left - insets.right, height - insets.top - insets.bottom)
        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()

        val heightAboveButtons = (safeArea.height - lrButtonsSize - largeButtonsSize).coerceAtLeast(0)
        val stackedWidth = min(safeArea.width, (heightAboveButtons * GBA_ASPECT_RATIO).toInt())
        val stackedScreen = Rect(safeArea.x + (safeArea.width - stackedWidth) / 2, safeArea.y, stackedWidth, (stackedWidth / GBA_ASPECT_RATIO).toInt())
        val betweenColumns = Rect(safeArea.x + largeButtonsSize, safeArea.y, (safeArea.width - largeButtonsSize * 2).coerceAtLeast(0), safeArea.height)
        val columnsScreen = fitRectIn(betweenColumns, GBA_ASPECT_RATIO)
        val fittedScreen = fitRectIn(safeArea, GBA_ASPECT_RATIO)

        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()
        // The left column holds L, the utility row, Select and the D-pad one above the other
        val doColumnsFit = safeArea.height >= lrButtonsSize + (smallButtonsSize + spacing4dp) * 2 + largeButtonsSize
        // Below half the width the whole area allows, a picture off the buttons is too small to play on, so the buttons go over it
        val canUseColumns = doColumnsFit && columnsScreen.width * 2 >= fittedScreen.width
        val canUseRows = stackedScreen.width * 2 >= fittedScreen.width
        val useRows = canUseRows && (!canUseColumns || stackedScreen.width >= columnsScreen.width)

        val doesUtilityRowFitBetweenButtons = getButtonRowWidth(GBA_UTILITY_ROW.size, smallButtonsSize, spacing4dp) <= safeArea.width - largeButtonsSize * 2
        if (isExpanded) {
            val aboveButtons = safeArea.copy(height = heightAboveButtons)
            // At the bottom edge, as with the buttons hidden the picture goes on below their place
            val utilityRowTop = if (doesUtilityRowFitBetweenButtons) safeArea.bottom - smallButtonsSize else aboveButtons.bottom
            // The game's own screen is in the middle at the fitted one's size, and text starts near its edges
            val coveredWidth = safeArea.x + largeButtonsSize - fittedScreen.x
            val isGameClearOfColumns = coveredWidth * GBA_SCREEN_WIDTH <= MAX_COVERED_GAME_COLUMNS * fittedScreen.width
            val shownLayout = when {
                useRows -> buildGbaRowsLayout(safeArea, aboveButtons, aboveButtons.bottom, utilityRowTop)
                canUseColumns -> buildGbaColumnsLayout(safeArea, if (isGameClearOfColumns) safeArea else betweenColumns)
                else -> buildGbaRowsLayout(safeArea, safeArea, safeArea.y)
            }
            return if (areGameButtonsHidden) shownLayout.withScreen(safeArea) else shownLayout
        }

        val fullScreen = fittedScreen.copy(y = safeArea.y)
        val doesUtilityRowFitBelowFullScreen = fullScreen.bottom + smallButtonsSize <= safeArea.bottom && doesUtilityRowFitBetweenButtons
        if (useRows && stackedScreen.width < fullScreen.width && doesUtilityRowFitBelowFullScreen) {
            // The same utility row in both states, so the controls toggle does not move under the finger that pressed it
            val screenRect = if (areGameButtonsHidden) fullScreen else stackedScreen
            return buildGbaRowsLayout(safeArea, screenRect, stackedScreen.bottom, fullScreen.bottom)
        }

        val shownLayout = when {
            useRows -> buildGbaRowsLayout(safeArea, stackedScreen, stackedScreen.bottom)
            canUseColumns -> buildGbaColumnsLayout(safeArea, columnsScreen)
            else -> buildGbaRowsLayout(safeArea, fittedScreen, safeArea.y)
        }
        if (areGameButtonsHidden && stackedScreen.width < fittedScreen.width) {
            val shownToggleRect = shownLayout.components.orEmpty().first { it.component == LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT }.rect
            return buildGbaHiddenControlsLayout(safeArea, fittedScreen, shownToggleRect)
        }
        return shownLayout
    }

    // The utility buttons stay where they are, over the picture, so the controls toggle does not move under the finger that pressed it
    private fun ScreenLayout.withScreen(screenRect: Rect): ScreenLayout {
        return copy(components = components.orEmpty().map { if (it.component == LayoutComponent.TOP_SCREEN) it.copy(rect = screenRect) else it })
    }

    // D-pad, A/B, Select and Start along the bottom; L and R at [rowTop]; the utility row there too, or lower at [utilityRowTop]
    private fun buildGbaRowsLayout(safeArea: Rect, screenRect: Rect, rowTop: Int, utilityRowTop: Int = rowTop): ScreenLayout {
        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()
        val centerX = safeArea.x + safeArea.width / 2
        val bottom = safeArea.bottom
        // Select and Start go above a lowered utility row that leaves no room for them below it
        val isBottomTaken = utilityRowTop > rowTop && utilityRowTop + smallButtonsSize > bottom - smallButtonsSize
        val selectStartTop = if (isBottomTaken) utilityRowTop - spacing4dp - smallButtonsSize else bottom - smallButtonsSize

        val components = listOf(
            PositionedLayoutComponent(screenRect, LayoutComponent.TOP_SCREEN),
            PositionedLayoutComponent(Rect(safeArea.x, bottom - largeButtonsSize, largeButtonsSize, largeButtonsSize), LayoutComponent.DPAD),
            PositionedLayoutComponent(Rect(safeArea.right - largeButtonsSize, bottom - largeButtonsSize, largeButtonsSize, largeButtonsSize), LayoutComponent.BUTTONS_AB),
            PositionedLayoutComponent(Rect(safeArea.x, rowTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
            PositionedLayoutComponent(Rect(safeArea.right - lrButtonsSize, rowTop, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
            PositionedLayoutComponent(Rect(centerX - spacing4dp / 2 - smallButtonsSize, selectStartTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
            PositionedLayoutComponent(Rect(centerX + spacing4dp / 2, selectStartTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
        )
        return ScreenLayout(components + buildCenteredButtonRow(GBA_UTILITY_ROW, centerX, utilityRowTop, smallButtonsSize, spacing4dp))
    }

    // Only the utility buttons can be shown: in the left bar beside the picture, else in a bar above it, else over its top
    private fun buildGbaHiddenControlsLayout(safeArea: Rect, fittedScreen: Rect, shownToggleRect: Rect): ScreenLayout {
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()
        val sideBarWidth = fittedScreen.x - safeArea.x
        val columnHeight = getButtonRowWidth(GBA_UTILITY_ROW.size, smallButtonsSize, spacing4dp)
        if (sideBarWidth < smallButtonsSize || safeArea.height < columnHeight) {
            val canHoldRowAbove = safeArea.height - fittedScreen.height >= smallButtonsSize
            val screenRect = if (canHoldRowAbove) fittedScreen.copy(y = safeArea.bottom - fittedScreen.height) else fittedScreen
            return buildGbaRowsLayout(safeArea, screenRect, safeArea.y)
        }

        // The column starts at the shown controls toggle so the toggle stays under the finger, else at the bar's bottom clear of a status bar
        val canKeepToggle = shownToggleRect.x >= safeArea.x && shownToggleRect.right <= fittedScreen.x &&
            shownToggleRect.y >= safeArea.y && shownToggleRect.y + columnHeight <= safeArea.bottom
        val columnX = if (canKeepToggle) shownToggleRect.x else safeArea.x + (sideBarWidth - smallButtonsSize) / 2
        val columnTop = if (canKeepToggle) shownToggleRect.y else safeArea.bottom - columnHeight
        val layout = buildGbaRowsLayout(safeArea, fittedScreen, safeArea.y)
        return layout.copy(components = layout.components.orEmpty().map {
            val index = GBA_UTILITY_ROW.indexOf(it.component)
            if (index < 0) it else it.copy(rect = Rect(columnX, columnTop + index * (smallButtonsSize + spacing4dp), smallButtonsSize, smallButtonsSize))
        })
    }

    // L at the top of the left column and the utility row, Select and the D-pad at its bottom; R, Start and A/B down the right one
    private fun buildGbaColumnsLayout(safeArea: Rect, screenRect: Rect): ScreenLayout {
        val largeButtonsSize = dpToPixels(140f).toInt()
        val lrButtonsSize = dpToPixels(50f).toInt()
        val smallButtonsSize = dpToPixels(40f).toInt()
        val spacing4dp = dpToPixels(4f).toInt()
        val bottom = safeArea.bottom
        val rightColumnX = safeArea.right - largeButtonsSize
        val selectStartTop = bottom - largeButtonsSize - spacing4dp - smallButtonsSize

        val components = listOf(
            PositionedLayoutComponent(screenRect, LayoutComponent.TOP_SCREEN),
            PositionedLayoutComponent(Rect(safeArea.x, bottom - largeButtonsSize, largeButtonsSize, largeButtonsSize), LayoutComponent.DPAD),
            PositionedLayoutComponent(Rect(rightColumnX, bottom - largeButtonsSize, largeButtonsSize, largeButtonsSize), LayoutComponent.BUTTONS_AB),
            PositionedLayoutComponent(Rect(safeArea.x, safeArea.y, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_L),
            PositionedLayoutComponent(Rect(safeArea.right - lrButtonsSize, safeArea.y, lrButtonsSize, lrButtonsSize), LayoutComponent.BUTTON_R),
            PositionedLayoutComponent(Rect(safeArea.x + largeButtonsSize - smallButtonsSize, selectStartTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_SELECT),
            PositionedLayoutComponent(Rect(rightColumnX, selectStartTop, smallButtonsSize, smallButtonsSize), LayoutComponent.BUTTON_START),
        )
        // Low in the column, as a shown status bar pushes L down
        val utilityRow = buildCenteredButtonRow(GBA_UTILITY_ROW, safeArea.x + largeButtonsSize / 2, selectStartTop - spacing4dp - smallButtonsSize, smallButtonsSize, spacing4dp)
        return ScreenLayout(components + utilityRow)
    }

    // The largest rect of [aspectRatio] centered in [area]
    private fun fitRectIn(area: Rect, aspectRatio: Float): Rect {
        return if (area.width.toFloat() / area.height > aspectRatio) {
            val fittedWidth = (area.height * aspectRatio).toInt()
            Rect(area.x + (area.width - fittedWidth) / 2, area.y, fittedWidth, area.height)
        } else {
            val fittedHeight = (area.width / aspectRatio).toInt()
            Rect(area.x, area.y + (area.height - fittedHeight) / 2, area.width, fittedHeight)
        }
    }

    fun buildSingleScreenLayout(width: Int, height: Int, screenComponent: LayoutComponent): ScreenLayout {
        val screenView = centerScreenIn(width, height)
        val positionedScreenComponent = PositionedLayoutComponent(screenView, screenComponent)

        return ScreenLayout(listOf(positionedScreenComponent))
    }

    private fun centerScreenIn(width: Int, height: Int): Rect {
        val areaAspectRatio = width.toFloat() / height
        return if (areaAspectRatio > consoleAspectRatio) {
            // Center horizontally
            val scale = height.toFloat() / SCREEN_HEIGHT
            val scaledWidth = (SCREEN_WIDTH * scale).toInt()
            Rect((width - scaledWidth) / 2, 0, scaledWidth, height)
        } else {
            // Center vertically
            val scale = width.toFloat() / SCREEN_WIDTH
            val scaledHeight = (SCREEN_HEIGHT * scale).toInt()
            Rect(0, (height - scaledHeight) / 2, width, scaledHeight)
        }
    }
}
private val GBA_UTILITY_ROW = listOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT, LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE, LayoutComponent.BUTTON_PAUSE)

/** Row of small utility buttons centered between L and R at [rowTop]; buttons that don't fit move to the nearest free spot. */
private fun buildUtilityButtons(
    safeArea: Rect,
    rowTop: Int,
    lrButtonsSize: Int,
    buttonSize: Int,
    spacing: Int,
    otherComponents: List<PositionedLayoutComponent>,
): List<PositionedLayoutComponent> {
    val rowComponents = listOf(
        LayoutComponent.BUTTON_SWAP_SCREENS,
        LayoutComponent.BUTTON_HINGE,
        LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT,
        LayoutComponent.BUTTON_MICROPHONE_TOGGLE,
        LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE,
        LayoutComponent.BUTTON_PAUSE,
    )
    // In the order they're taken out of the row
    val movableComponents = listOf(LayoutComponent.BUTTON_PAUSE, LayoutComponent.BUTTON_SWAP_SCREENS)
    val centerX = safeArea.x + safeArea.width / 2

    val minRowSize = rowComponents.size - movableComponents.size
    val rowSize = (rowComponents.size downTo minRowSize).firstOrNull { size ->
        getButtonRowWidth(size, buttonSize, spacing) + (lrButtonsSize + spacing) * 2 <= safeArea.width
    } ?: minRowSize
    if (rowSize == rowComponents.size) {
        return buildCenteredButtonRow(rowComponents, centerX, rowTop, buttonSize, spacing)
    }

    val movedComponents = movableComponents.take(rowComponents.size - rowSize).toSet()
    val row = buildCenteredButtonRow(rowComponents - movedComponents, centerX, rowTop, buttonSize, spacing)
    // The buttons taken out keep their order from the row
    val movedRowComponents = rowComponents.filter { it in movedComponents }
    val movedRowWidth = getButtonRowWidth(movedRowComponents.size, buttonSize, spacing)
    val movedRowRect = findFreeSpotAboveOrBelowRow(safeArea, centerX - movedRowWidth / 2, movedRowWidth, rowTop, buttonSize, spacing, otherComponents + row) ?: run {
        // No free spot: put them over the top screen's top-right corner (it takes no input), or the safe area's
        val screenRect = (otherComponents.firstOrNull { it.component == LayoutComponent.TOP_SCREEN } ?: otherComponents.firstOrNull { it.isScreen() })?.rect ?: safeArea
        Rect(screenRect.right - spacing - movedRowWidth, screenRect.y + spacing, movedRowWidth, buttonSize)
    }

    return row + buildCenteredButtonRow(movedRowComponents, movedRowRect.x + movedRowWidth / 2, movedRowRect.y, buttonSize, spacing)
}

/** Landscape utility row with soft-input and mic flanking [centerX]; buttons that would hit L move to a free spot below. */
private fun buildLandscapeUtilityButtons(
    safeArea: Rect,
    centerX: Int,
    rowTop: Int,
    lrButtonsSize: Int,
    buttonSize: Int,
    spacing: Int,
    otherComponents: List<PositionedLayoutComponent>,
): List<PositionedLayoutComponent> {
    val rowComponents = listOf(
        LayoutComponent.BUTTON_PAUSE,
        LayoutComponent.BUTTON_SWAP_SCREENS,
        LayoutComponent.BUTTON_HINGE,
        LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT,
        LayoutComponent.BUTTON_MICROPHONE_TOGGLE,
        LayoutComponent.BUTTON_FAST_FORWARD_TOGGLE,
    )
    val pitch = buttonSize + spacing
    val rowLeft = centerX - spacing / 2 - buttonSize - rowComponents.indexOf(LayoutComponent.BUTTON_TOGGLE_SOFT_INPUT) * pitch
    val row = rowComponents.mapIndexed { index, component ->
        PositionedLayoutComponent(Rect(rowLeft + index * pitch, rowTop, buttonSize, buttonSize), component)
    }

    val minX = safeArea.x + lrButtonsSize + spacing
    val (movedButtons, fittingButtons) = row.partition { it.rect.x < minX }
    // Nothing to move, or a window too narrow for any of it, where there's nowhere better to put them
    if (movedButtons.isEmpty() || fittingButtons.isEmpty()) {
        return row
    }

    val placedRects = (otherComponents.filter { it.component != LayoutComponent.TOP_SCREEN } + fittingButtons).map { it.rect }.toMutableList()
    val secondRowLeft = fittingButtons.first().rect.x
    val secondRowTop = rowTop + pitch
    return fittingButtons + movedButtons.mapIndexed { index, button ->
        val preferredRect = Rect(secondRowLeft + index * pitch, secondRowTop, buttonSize, buttonSize)
        // With no free spot at all, the second row is still the best place, even if it overlaps something
        val rect = findFreeSpotUnderRow(safeArea, preferredRect, spacing, placedRects) ?: preferredRect
        placedRects.add(rect)
        button.copy(rect = rect)
    }
}

/** Nearest spot at or below [preferredRect] that overlaps none of [placedRects], scanning from the preferred x outwards. */
private fun findFreeSpotUnderRow(safeArea: Rect, preferredRect: Rect, spacing: Int, placedRects: List<Rect>): Rect? {
    val step = spacing.coerceAtLeast(1)
    val xs = (safeArea.x..safeArea.right - preferredRect.width).let { range ->
        // Lined up with the preferred spot, so it's tried first
        val firstX = range.first + Math.floorMod(preferredRect.x - range.first, step)
        (firstX..range.last step step).sortedBy { abs(it - preferredRect.x) }
    }
    val ys = preferredRect.y..safeArea.bottom - preferredRect.height step preferredRect.height + spacing

    return ys.asSequence()
        .flatMap { y -> xs.asSequence().map { x -> Rect(x, y, preferredRect.width, preferredRect.height) } }
        .firstOrNull { candidate -> placedRects.none { it.overlaps(candidate) } }
}

private fun getButtonRowWidth(buttonCount: Int, buttonSize: Int, spacing: Int): Int {
    return buttonSize * buttonCount + spacing * (buttonCount - 1)
}

private fun buildCenteredButtonRow(components: List<LayoutComponent>, centerX: Int, top: Int, buttonSize: Int, spacing: Int): List<PositionedLayoutComponent> {
    val rowLeft = centerX - getButtonRowWidth(components.size, buttonSize, spacing) / 2

    return components.mapIndexed { index, component ->
        PositionedLayoutComponent(Rect(rowLeft + index * (buttonSize + spacing), top, buttonSize, buttonSize), component)
    }
}

/** Spot [width] wide at [x] above or below the row at [rowTop] that overlaps nothing, centered if no room. */
private fun findFreeSpotAboveOrBelowRow(safeArea: Rect, x: Int, width: Int, rowTop: Int, buttonSize: Int, spacing: Int, placedComponents: List<PositionedLayoutComponent>): Rect? {
    val rowBottom = rowTop + buttonSize
    val columnRects = placedComponents.map { it.rect }.filter { it.x < x + width && x < it.right }

    val freeSpaceTop = columnRects.map { it.bottom }.filter { it <= rowTop }.fold(safeArea.y) { top, bottom -> maxOf(top, bottom) }
    val aboveRect = Rect(x, rowTop - buttonSize - min(spacing, (rowTop - freeSpaceTop - buttonSize) / 2), width, buttonSize)

    val freeSpaceBottom = columnRects.map { it.y }.filter { it >= rowBottom }.fold(safeArea.bottom) { bottom, top -> min(bottom, top) }
    val belowRect = Rect(x, rowBottom + min(spacing, (freeSpaceBottom - rowBottom - buttonSize) / 2), width, buttonSize)

    return listOf(aboveRect, belowRect).firstOrNull { candidate ->
        safeArea.contains(candidate) && placedComponents.none { it.rect.overlaps(candidate) }
    }
}
