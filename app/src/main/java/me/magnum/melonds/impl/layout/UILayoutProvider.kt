package me.magnum.melonds.impl.layout

import kotlinx.coroutines.FlowPreview
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.debounce
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.ui.Orientation
import kotlin.time.Duration.Companion.milliseconds

@OptIn(FlowPreview::class)
class UILayoutProvider(private val defaultLayoutProvider: DefaultLayoutProvider) {

    private val currentUiSize = MutableStateFlow<Point?>(null)
    private val currentUiInsets = MutableStateFlow<Insets?>(null)
    private val currentOrientation = MutableStateFlow<Orientation?>(null)
    private val currentFolds = MutableStateFlow<List<ScreenFold>?>(null)
    private val currentDisplays = MutableStateFlow<LayoutDisplayPair?>(null)

    private val currentLayoutVariant = combine(currentUiSize, currentUiInsets, currentOrientation, currentFolds, currentDisplays) { size, insets, orientation, folds, displays ->
        if (size == null || insets == null || orientation == null || folds == null || displays == null) {
            null
        } else {
            UILayoutVariant(size, insets, orientation, folds, displays)
        }
    }.distinctUntilChanged().debounce(50.milliseconds) // Debounce to avoid emitting multiple values when different configurations are updated at the same time

    private val _currentLayoutConfiguration = MutableStateFlow<LayoutConfiguration?>(null)
    // Whether the game's on-screen buttons are hidden, which gives a GBA picture the room they took
    private val _areGameButtonsHidden = MutableStateFlow(false)
    val areGameButtonsHidden = _areGameButtonsHidden.asStateFlow()
    // Whether the game draws past its screen (EXPAND), so the built-in layout's screen takes all the room
    private val isGbaExpanded = MutableStateFlow(false)
    // The configuration with the options for a GBA layout only, so a change of one rebuilds no DS layout
    private val configurationWithGbaOptions = combine(_currentLayoutConfiguration, areGameButtonsHidden, isGbaExpanded) { layoutConfiguration, gameButtonsHidden, isExpanded ->
        val isGba = layoutConfiguration?.system == RomSystem.GBA
        layoutConfiguration?.let { it to GbaOptions(gameButtonsHidden && isGba, isExpanded && isGba) }
    }.distinctUntilChanged()

    val currentLayout = combine(configurationWithGbaOptions, currentLayoutVariant) { layoutConfiguration, variant ->
        if (layoutConfiguration == null || variant == null) {
            null
        } else {
            variant to getOptimalLayoutForVariant(layoutConfiguration.first, variant, layoutConfiguration.second)
        }
    }

    /** The layout picked for the current variant with the configuration it was picked from, so the two match. */
    val currentLayoutWithConfiguration = combine(configurationWithGbaOptions, currentLayoutVariant) { layoutConfiguration, variant ->
        if (layoutConfiguration == null || variant == null) {
            null
        } else {
            layoutConfiguration.first to getOptimalLayoutForVariant(layoutConfiguration.first, variant, layoutConfiguration.second)
        }
    }

    /** What [currentLayout] would give for [layoutConfiguration] and the current variant, without making it the current one. */
    fun observeLayoutsOf(layoutConfiguration: LayoutConfiguration): Flow<VariantLayouts?> = currentLayoutVariant.map { variant ->
        variant?.let {
            val layout = getOptimalLayoutForVariant(layoutConfiguration, it, GbaOptions(areGameButtonsHidden = false, isGbaExpanded.value))
            val layoutWithoutButtons = if (layoutConfiguration.system == RomSystem.GBA) {
                getOptimalLayoutForVariant(layoutConfiguration, it, GbaOptions(areGameButtonsHidden = true, isGbaExpanded.value))
            } else {
                layout
            }
            VariantLayouts(it, layout, layoutWithoutButtons)
        }
    }

    /** A configuration's [layout] for [variant], and the one while the game's on-screen buttons are hidden, which only differs for a GBA layout. */
    class VariantLayouts(val variant: UILayoutVariant, val layout: UILayout, val layoutWithoutButtons: UILayout)

    // What the built-in GBA layout depends on besides the window
    private data class GbaOptions(val areGameButtonsHidden: Boolean, val isExpanded: Boolean)

    fun setGameButtonsHidden(areHidden: Boolean) {
        _areGameButtonsHidden.value = areHidden
    }

    /** Whether the session's GBA game has EXPAND. */
    fun setGbaExpanded(isExpanded: Boolean) {
        isGbaExpanded.value = isExpanded
    }

    fun updateCurrentOrientation(orientation: Orientation) {
        currentOrientation.value = orientation
    }

    fun updateUiSize(width: Int, height: Int) {
        currentUiSize.value = Point(width, height)
    }

    fun updateUiInsets(insets: Insets) {
        currentUiInsets.value = insets
    }

    fun updateFolds(folds: List<ScreenFold>) {
        currentFolds.value = folds
    }

    fun updateDisplays(displays: LayoutDisplayPair) {
        currentDisplays.value = displays
    }

    fun setCurrentLayoutConfiguration(layoutConfiguration: LayoutConfiguration) {
        _currentLayoutConfiguration.value = layoutConfiguration
    }

    private fun getOptimalLayoutForVariant(layoutConfiguration: LayoutConfiguration, variant: UILayoutVariant, gbaOptions: GbaOptions): UILayout {
        val exactLayoutMatch = layoutConfiguration.layoutVariants[variant]
        if (exactLayoutMatch != null) {
            return populateLayoutIfRequired(layoutConfiguration, exactLayoutMatch, variant, gbaOptions)
        }

        val bestLayoutVariant = findSimilarLayoutVariant(layoutConfiguration, variant, gbaOptions)
        if (bestLayoutVariant != null) {
            return populateLayoutIfRequired(layoutConfiguration, bestLayoutVariant, variant, gbaOptions)
        }

        return buildDefaultLayout(layoutConfiguration, variant, gbaOptions)
    }

    // A GBA configuration's default is the built-in GBA layout, which alone reacts to the options
    private fun buildDefaultLayout(layoutConfiguration: LayoutConfiguration, variant: UILayoutVariant, gbaOptions: GbaOptions): UILayout {
        return when (layoutConfiguration.system) {
            RomSystem.DS -> defaultLayoutProvider.buildDefaultLayout(variant)
            RomSystem.GBA -> defaultLayoutProvider.buildDefaultGbaLayout(variant, gbaOptions.areGameButtonsHidden, gbaOptions.isExpanded)
        }
    }

    /** Populates [layout] with default components if the user placed none. */
    private fun populateLayoutIfRequired(layoutConfiguration: LayoutConfiguration, layout: UILayout, variant: UILayoutVariant, gbaOptions: GbaOptions): UILayout {
        val mainScreenRequiresDefaultLayout = layout.mainScreenLayout.components == null
        val secondaryScreenRequiresDefaultLayout = layout.secondaryScreenLayout.components == null && variant.displays.secondaryScreenDisplay != null
        val requiresDefaultLayout = mainScreenRequiresDefaultLayout || secondaryScreenRequiresDefaultLayout

        return if (requiresDefaultLayout) {
            val defaultLayout = buildDefaultLayout(layoutConfiguration, variant, gbaOptions)
            val mainScreenLayout = if (mainScreenRequiresDefaultLayout) {
                layout.mainScreenLayout.copy(components = defaultLayout.mainScreenLayout.components)
            } else {
                layout.mainScreenLayout
            }
            val secondaryScreenLayout = if (secondaryScreenRequiresDefaultLayout) {
                layout.secondaryScreenLayout.copy(components = defaultLayout.secondaryScreenLayout.components)
            } else {
                layout.secondaryScreenLayout
            }
            UILayout(mainScreenLayout, secondaryScreenLayout, layout.wideAspect)
        } else {
            layout
        }
    }

    /** Finds a layout variant compatible with [variant], falling back to any variant if no exact match. */
    private fun findSimilarLayoutVariant(
        layoutConfiguration: LayoutConfiguration,
        variant: UILayoutVariant,
        gbaOptions: GbaOptions,
    ): UILayout? {
        if (variant.displays.secondaryScreenDisplay != null) {
            // With two displays, try the layout with the screens swapped, without the variant details that only describe the main screen
            val swappedDisplayVariant = variant.copy(
                uiSize = Point(),
                orientation = Orientation.PORTRAIT,
                folds = emptyList(),
                displays = variant.displays.copy(
                    mainScreenDisplay = variant.displays.secondaryScreenDisplay,
                    secondaryScreenDisplay = variant.displays.mainScreenDisplay,
                ),
            )
            val swappedDisplaysLayoutConfigurationVariants = layoutConfiguration.layoutVariants.map {
                it.key.copy(uiSize = Point(), orientation = Orientation.PORTRAIT, folds = emptyList()) to it.value
            }.toMap()
            val swappedDisplayMatch = swappedDisplaysLayoutConfigurationVariants[swappedDisplayVariant]
            if (swappedDisplayMatch != null) {
                // Swap the layouts so that they match the original configuration
                return swappedDisplayMatch.copy(
                    mainScreenLayout = swappedDisplayMatch.secondaryScreenLayout,
                    secondaryScreenLayout = swappedDisplayMatch.mainScreenLayout,
                )
            }

            // Match a secondary display of the same type and size, so its id is left out of the comparison
            val strippedDisplayInformation = variant.displays.copy(
                secondaryScreenDisplay = variant.displays.secondaryScreenDisplay.copy(id = -1),
            )
            val strippedLayoutConfigurationVariants = layoutConfiguration.layoutVariants.map {
                val strippedDisplays = it.key.displays.copy(
                    secondaryScreenDisplay = it.key.displays.secondaryScreenDisplay?.copy(id = -1),
                )
                it.key.copy(displays = strippedDisplays) to it.value
            }.toMap()

            val simplifiedVariant = variant.copy(displays = strippedDisplayInformation)
            val equivalentMatch = strippedLayoutConfigurationVariants[simplifiedVariant]
            if (equivalentMatch != null) {
                return equivalentMatch
            }

            // Find a layout without a secondary display but with a comparable main screen; reuse its main screen config.
            val noSecondaryDisplayVariant = variant.copy(displays = variant.displays.copy(secondaryScreenDisplay = null))
            val noSecondaryDisplayMatch = layoutConfiguration.layoutVariants[noSecondaryDisplayVariant]
            // Moving a DS screen to the other display; a GBA layout's screen stays where the player saved it
            if (noSecondaryDisplayMatch != null && layoutConfiguration.system == RomSystem.DS) {
                // Copy screen layouts from the default layout
                val defaultLayout = buildDefaultLayout(layoutConfiguration, variant, gbaOptions)
                val mainScreenLayoutComponents = noSecondaryDisplayMatch.mainScreenLayout.components.orEmpty().toMutableList().apply {
                    removeAll { it.isScreen() }
                    defaultLayout.mainScreenLayout.components?.filter { it.isScreen() }?.let {
                        addAll(0, it)
                    }
                }
                val mainScreenLayout = noSecondaryDisplayMatch.mainScreenLayout.copy(components = mainScreenLayoutComponents)
                return noSecondaryDisplayMatch.copy(
                    mainScreenLayout = mainScreenLayout,
                    secondaryScreenLayout = defaultLayout.secondaryScreenLayout,
                )
            }
        }

        val bestVariant = layoutConfiguration.layoutVariants.entries.firstOrNull {
            it.key.orientation == variant.orientation && it.key.uiSize == variant.uiSize
        }
        if (bestVariant != null) {
            if (bestVariant.key.uiInsets == variant.uiInsets) {
                return bestVariant.value
            }

            // If insets don't match, check if they are rotated 180º
            val rotatedInsets = with(bestVariant.key.uiInsets) {
                Insets(left = right, top = bottom, right = left, bottom = top)
            }
            if (rotatedInsets == variant.uiInsets) {
                val layoutBounds = getLayoutBoundingRect(bestVariant.value.mainScreenLayout)
                if (layoutBounds == null) {
                    // A layout with no components is used only for its background
                    return bestVariant.value
                }

                val safeUiWidth = bestVariant.key.uiSize.x - (bestVariant.key.uiInsets.left + bestVariant.key.uiInsets.right)
                val safeUiHeight = bestVariant.key.uiSize.y - (bestVariant.key.uiInsets.top + bestVariant.key.uiInsets.bottom)
                val safeUiBounds = Rect(bestVariant.key.uiInsets.left, bestVariant.key.uiInsets.top, safeUiWidth, safeUiHeight)
                // Check if the layout fits inside the safe UI bounds
                if (safeUiBounds.contains(layoutBounds)) {
                    // Offset components to adjust to new UI insets
                    val offset = -bestVariant.key.uiInsets.left + bestVariant.key.uiInsets.right
                    val offsetComponents = bestVariant.value.mainScreenLayout.components?.map {
                        it.copy(rect = it.rect.copy(x = it.rect.x + offset))
                    }

                    return bestVariant.value.copy(mainScreenLayout = bestVariant.value.mainScreenLayout.copy(components = offsetComponents))
                } else {
                    // Kept as is although it reaches into the insets, since the user may have placed it there on purpose
                    return bestVariant.value
                }
            }
        }

        return null
    }

    private fun getLayoutBoundingRect(layout: ScreenLayout): Rect? {
        if (layout.components.isNullOrEmpty()) {
            return null
        }

        var minX = Int.MAX_VALUE
        var minY = Int.MAX_VALUE
        var maxX = 0
        var maxY = 0

        layout.components.forEach {
            minX = minOf(minX, it.rect.x)
            minY = minOf(minY, it.rect.y)
            maxX = maxOf(maxX, it.rect.right)
            maxY = maxOf(maxY, it.rect.bottom)
        }

        val boundsWidth = maxX - minX
        val boundsHeight = maxY - minY
        return Rect(minX, minY, boundsWidth, boundsHeight)
    }
}