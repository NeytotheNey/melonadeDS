package me.magnum.melonds.ui.layouteditor

import androidx.lifecycle.SavedStateHandle
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import dagger.hilt.android.lifecycle.HiltViewModel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChangedBy
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutConfiguration.LayoutOrientation
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenFold
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.layout.WidescreenAspect
import me.magnum.melonds.domain.model.layout.widenTopScreens
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.repositories.BackgroundRepository
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.ui.layouteditor.model.CurrentLayoutState
import me.magnum.melonds.ui.layouteditor.model.LayoutBackgroundProperties
import me.magnum.melonds.ui.layouteditor.model.LayoutTarget
import java.util.UUID
import javax.inject.Inject

@HiltViewModel
class LayoutEditorViewModel @Inject constructor(
    private val layoutsRepository: LayoutsRepository,
    private val backgroundsRepository: BackgroundRepository,
    private val uiLayoutProvider: UILayoutProvider,
    private val savedStateHandle: SavedStateHandle
) : ViewModel() {

    val layoutSystem = savedStateHandle.get<RomSystem>(LayoutEditorActivity.KEY_LAYOUT_SYSTEM) ?: RomSystem.DS

    /** The configuration as opened or last saved, for revert and unsaved-change detection. */
    private var initialLayoutConfiguration: LayoutConfiguration? = null
    private var currentLayoutVariant: UILayoutVariant? = null
    // Ratio of a new wide layout, applied to each variant it's shown in until the first save
    private var newLayoutWideAspect: WidescreenAspect? = null

    // Only has steps of the shown variant, so an undo never changes a layout that isn't on screen
    private val undoHistory = LayoutUndoHistory()
    private var undoCount = 0
    val canUndo = undoHistory.canUndo

    private val _currentLayoutConfiguration = MutableStateFlow<LayoutConfiguration?>(null)
    val currentLayoutConfiguration = _currentLayoutConfiguration.asStateFlow()

    private val _mainScreenBackground = MutableStateFlow<RuntimeBackground?>(null)
    val mainScreenBackground = _mainScreenBackground.asStateFlow()

    private val _secondaryScreenBackground = MutableStateFlow<RuntimeBackground?>(null)
    val secondaryScreenBackground = _secondaryScreenBackground.asStateFlow()

    private val _currentLayout = MutableStateFlow<CurrentLayoutState?>(null)
    val currentLayout = _currentLayout.asStateFlow()

    private val _mainScreenBackgroundProperties = MutableStateFlow<LayoutBackgroundProperties?>(null)
    val mainScreenBackgroundProperties by lazy {
        viewModelScope.launch {
            currentLayout.filterNotNull().map {
                LayoutBackgroundProperties(it.layout.mainScreenLayout.backgroundId, it.layout.mainScreenLayout.backgroundMode)
            }.collect(_mainScreenBackgroundProperties)
        }
        _mainScreenBackgroundProperties.asStateFlow()
    }

    private val _secondaryScreenBackgroundProperties = MutableStateFlow<LayoutBackgroundProperties?>(null)
    val secondaryScreenBackgroundProperties by lazy {
        viewModelScope.launch {
            currentLayout.filterNotNull().map {
                LayoutBackgroundProperties(it.layout.secondaryScreenLayout.backgroundId, it.layout.secondaryScreenLayout.backgroundMode)
            }.collect(_secondaryScreenBackgroundProperties)
        }
        _secondaryScreenBackgroundProperties.asStateFlow()
    }

    init {
        val layoutId = savedStateHandle.get<String?>(LayoutEditorActivity.KEY_LAYOUT_ID)?.let { UUID.fromString(it) }
        if (layoutId != null) {
            viewModelScope.launch {
                val initialLayout = layoutsRepository.getLayout(layoutId)
                initialLayoutConfiguration = initialLayout
                _currentLayoutConfiguration.value = initialLayout
            }
        } else {
            val newLayoutWideAspect = WidescreenAspect.fromKey(savedStateHandle.get<String>(LayoutEditorActivity.KEY_NEW_LAYOUT_WIDE_ASPECT))
            val newLayout = LayoutConfiguration.newCustom(layoutSystem)
            this.newLayoutWideAspect = newLayoutWideAspect
            initialLayoutConfiguration = newLayout
            _currentLayoutConfiguration.value = newLayout
        }

        viewModelScope.launch {
            _currentLayoutConfiguration.filterNotNull().collect {
                undoHistory.record(it)
                uiLayoutProvider.setCurrentLayoutConfiguration(it)
            }
        }

        viewModelScope.launch {
            uiLayoutProvider.currentLayout.collect {
                if (it == null) {
                    _currentLayout.value = null
                } else {
                    val (variant, layout) = it
                    val currentLayoutConfig = _currentLayoutConfiguration.value ?: return@collect
                    if (variant != currentLayoutVariant) {
                        undoHistory.startFrom(currentLayoutConfig)
                    }
                    currentLayoutVariant = variant
                    _currentLayout.value = CurrentLayoutState(layout, currentLayoutConfig.orientation, currentLayoutConfig.areButtonsSwapped, undoCount)

                    val newWideAspect = newLayoutWideAspect
                    if (newWideAspect != null && currentLayoutConfig.id == null && currentLayoutConfig.layoutVariants[variant] == null) {
                        val widenedLayout = currentLayoutConfig.copy(layoutVariants = getVariantsWithShownAspect(currentLayoutConfig.layoutVariants, newWideAspect))
                        // The widened layout is where the new layout starts, so it counts as unchanged unless something else changed
                        if (currentLayoutConfig == initialLayoutConfiguration) {
                            initialLayoutConfiguration = widenedLayout
                        }
                        undoHistory.replaceCurrent(widenedLayout)
                        _currentLayoutConfiguration.value = widenedLayout
                    }
                }
            }
        }
        viewModelScope.launch {
            _currentLayout.distinctUntilChangedBy { it?.layout?.mainScreenLayout?.backgroundId to it?.layout?.mainScreenLayout?.backgroundMode }.collect {
                if (it != null) {
                    loadMainScreenBackgroundBackground(it.layout.mainScreenLayout.backgroundId, it.layout.mainScreenLayout.backgroundMode)
                } else {
                    // Unloads the background; the mode doesn't matter
                    loadMainScreenBackgroundBackground(null, BackgroundMode.FIT_CENTER)
                }
            }
        }
        viewModelScope.launch {
            _currentLayout.distinctUntilChangedBy { it?.layout?.secondaryScreenLayout?.backgroundId to it?.layout?.secondaryScreenLayout?.backgroundMode }.collect {
                if (it != null) {
                    loadSecondaryScreenBackgroundBackground(it.layout.secondaryScreenLayout.backgroundId, it.layout.secondaryScreenLayout.backgroundMode)
                } else {
                    // Unloads the background; the mode doesn't matter
                    loadSecondaryScreenBackgroundBackground(null, BackgroundMode.FIT_CENTER)
                }
            }
        }
    }

    fun setCurrentSystemOrientation(orientation: Orientation) {
        uiLayoutProvider.updateCurrentOrientation(orientation)
    }

    fun setCurrentUiSize(width: Int, height: Int) {
        uiLayoutProvider.updateUiSize(width, height)
    }

    fun setUiInsets(insets: Insets) {
        uiLayoutProvider.updateUiInsets(insets)
    }

    fun setScreenFolds(folds: List<ScreenFold>) {
        uiLayoutProvider.updateFolds(folds)
    }

    fun setConnectedDisplays(displays: LayoutDisplayPair) {
        uiLayoutProvider.updateDisplays(displays)
    }

    suspend fun getBackgroundName(backgroundId: UUID): String? {
        return backgroundsRepository.getBackground(backgroundId)?.name
    }

    private fun loadMainScreenBackgroundBackground(backgroundId: UUID?, mode: BackgroundMode) {
        if (backgroundId == null) {
            _mainScreenBackground.value = RuntimeBackground(null, mode)
        } else {
            viewModelScope.launch {
                val background = backgroundsRepository.getBackground(backgroundId)
                _mainScreenBackground.value = RuntimeBackground(background, mode)
            }
        }
    }

    private fun loadSecondaryScreenBackgroundBackground(backgroundId: UUID?, mode: BackgroundMode) {
        if (backgroundId == null) {
            _secondaryScreenBackground.value = RuntimeBackground(null, mode)
        } else {
            viewModelScope.launch {
                val background = backgroundsRepository.getBackground(backgroundId)
                _secondaryScreenBackground.value = RuntimeBackground(background, mode)
            }
        }
    }

    fun setCurrentLayoutName(name: String) {
        _currentLayoutConfiguration.update {
            it?.copy(
                name = name
            )
        }
    }

    fun saveCurrentLayout() {
        val currentConfiguration = _currentLayoutConfiguration.value ?: return
        // Give new layouts their ID now, so that saving again updates the same layout instead of creating a copy
        val layoutToSave = if (currentConfiguration.id == null) {
            currentConfiguration.copy(id = UUID.randomUUID())
        } else {
            currentConfiguration
        }

        _currentLayoutConfiguration.value = layoutToSave
        initialLayoutConfiguration = layoutToSave
        // Remember the ID so that, if the process is killed, the editor reopens this layout instead of starting a new one
        savedStateHandle[LayoutEditorActivity.KEY_LAYOUT_ID] = layoutToSave.id.toString()
        viewModelScope.launch {
            layoutsRepository.saveLayout(layoutToSave)
        }
    }

    /** Whether the configuration differs from the opened or saved one; store editor changes first. */
    fun hasUnsavedChanges(): Boolean {
        val currentConfiguration = _currentLayoutConfiguration.value ?: return false
        return currentConfiguration != initialLayoutConfiguration
    }

    fun revertLayoutChanges() {
        _currentLayoutConfiguration.value = initialLayoutConfiguration
    }

    fun resetLayout() {
        _currentLayoutConfiguration.update {
            it?.copy(
                orientation = LayoutOrientation.FOLLOW_SYSTEM,
                useCustomOpacity = false,
                opacity = 50,
                layoutVariants = emptyMap(),
                areButtonsSwapped = false,
            )
        }
    }

    fun saveLayoutToCurrentConfiguration(
        layoutComponents: List<PositionedLayoutComponent>?,
        secondaryDisplayLayoutComponents: List<PositionedLayoutComponent>?,
        areButtonsSwapped: Boolean?,
    ) {
        _currentLayoutConfiguration.update {
            it?.withShownChanges(layoutComponents, secondaryDisplayLayoutComponents, areButtonsSwapped)
        }
    }

    /** Makes what changed since the last call one undo step; nothing is stored, as that shows the layout again and ends the selection. */
    fun recordLayoutChange(
        layoutComponents: List<PositionedLayoutComponent>?,
        secondaryDisplayLayoutComponents: List<PositionedLayoutComponent>?,
        areButtonsSwapped: Boolean?,
    ) {
        _currentLayoutConfiguration.value?.let {
            undoHistory.record(it.withShownChanges(layoutComponents, secondaryDisplayLayoutComponents, areButtonsSwapped))
        }
    }

    /** Takes back the last change and shows the layout again; returns false if there is none. */
    fun undo(): Boolean {
        val configuration = undoHistory.undo() ?: return false
        undoCount++
        if (configuration == _currentLayoutConfiguration.value) {
            // The change was never stored, so the layout provider has nothing new to give
            _currentLayout.update { it?.copy(undoCount = undoCount) }
        } else {
            _currentLayoutConfiguration.value = configuration
        }
        return true
    }

    /** Puts what the editor shows in the configuration, where null is what the user didn't change. */
    private fun LayoutConfiguration.withShownChanges(
        layoutComponents: List<PositionedLayoutComponent>?,
        secondaryDisplayLayoutComponents: List<PositionedLayoutComponent>?,
        areButtonsSwapped: Boolean?,
    ): LayoutConfiguration {
        val configuration = if (areButtonsSwapped != null) copy(areButtonsSwapped = areButtonsSwapped) else this
        val variant = currentLayoutVariant ?: return configuration
        val shownLayout = _currentLayout.value?.layout ?: return configuration
        return configuration.withComponents(variant, shownLayout, layoutComponents, secondaryDisplayLayoutComponents)
    }

    fun savePropertiesToCurrentConfiguration(name: String?, orientation: LayoutOrientation, useCustomOpacity: Boolean, layoutOpacity: Int) {
        _currentLayoutConfiguration.value?.let {
            _currentLayoutConfiguration.value = it.copy(
                name = name,
                orientation = orientation,
                useCustomOpacity = useCustomOpacity,
                opacity = layoutOpacity
            )
        }
    }

    /** Sets the shown variant's widescreen ratio and returns whether the shown layout changes; store editor changes first. */
    fun setWideAspect(wideAspect: WidescreenAspect?): Boolean {
        val currentConfiguration = _currentLayoutConfiguration.value ?: return false
        val variant = currentLayoutVariant ?: return false
        val newConfiguration = currentConfiguration.copy(layoutVariants = getVariantsWithShownAspect(currentConfiguration.layoutVariants, wideAspect))
        _currentLayoutConfiguration.value = newConfiguration
        // A variant that was never saved gets an entry here, which can be the same as what was shown
        val newLayout = newConfiguration.layoutVariants[variant]
        return newLayout != currentConfiguration.layoutVariants[variant] && newLayout != _currentLayout.value?.layout
    }

    /** [layoutVariants] with the shown variant saved at [wideAspect], its top screen widened as in game. */
    private fun getVariantsWithShownAspect(layoutVariants: Map<UILayoutVariant, UILayout>, wideAspect: WidescreenAspect?): Map<UILayoutVariant, UILayout> {
        val currentVariant = currentLayoutVariant ?: return layoutVariants
        val shownLayout = _currentLayout.value?.layout ?: return layoutVariants
        val storedLayout = layoutVariants[currentVariant]
        val layout = UILayout(
            mainScreenLayout = storedLayout?.mainScreenLayout?.takeIf { it.components != null } ?: shownLayout.mainScreenLayout,
            secondaryScreenLayout = storedLayout?.secondaryScreenLayout?.takeIf { it.components != null } ?: shownLayout.secondaryScreenLayout,
            wideAspect = wideAspect,
        )
        val placedLayout = if (wideAspect != null) widenTopScreens(layout, currentVariant, wideAspect) else layout
        return layoutVariants + (currentVariant to placedLayout)
    }

    fun setBackgroundPropertiesBackgroundId(target: LayoutTarget, backgroundId: UUID?) {
        when (target) {
            LayoutTarget.MAIN_SCREEN -> _mainScreenBackgroundProperties.update {
                it?.copy(backgroundId = backgroundId)
            }
            LayoutTarget.SECONDARY_SCREEN -> _secondaryScreenBackgroundProperties.update {
                it?.copy(backgroundId = backgroundId)
            }
        }
    }

    fun setBackgroundPropertiesBackgroundMode(target: LayoutTarget, backgroundMode: BackgroundMode) {
        when (target) {
            LayoutTarget.MAIN_SCREEN -> _mainScreenBackgroundProperties.update {
                it?.copy(backgroundMode = backgroundMode)
            }
            LayoutTarget.SECONDARY_SCREEN -> _secondaryScreenBackgroundProperties.update {
                it?.copy(backgroundMode = backgroundMode)
            }
        }
    }

    fun saveBackgroundToCurrentConfiguration(target: LayoutTarget) {
        val currentVariant = currentLayoutVariant ?: return
        val currentBackgroundProperties = when (target) {
            LayoutTarget.MAIN_SCREEN -> _mainScreenBackgroundProperties.value
            LayoutTarget.SECONDARY_SCREEN -> _secondaryScreenBackgroundProperties.value
        } ?: return

        _currentLayoutConfiguration.update { layoutConfiguration ->
            layoutConfiguration?.copy(
                layoutVariants = layoutConfiguration.layoutVariants.toMutableMap().apply {
                    val updatedLayout = when (target) {
                        LayoutTarget.MAIN_SCREEN -> {
                            if (containsKey(currentVariant)) {
                                this[currentVariant]?.mainScreenLayout?.copy(
                                    backgroundId = currentBackgroundProperties.backgroundId,
                                    backgroundMode = currentBackgroundProperties.backgroundMode,
                                )?.let { updatedScreenLayout ->
                                    this[currentVariant]?.copy(mainScreenLayout = updatedScreenLayout)
                                }
                            } else {
                                UILayout(
                                    mainScreenLayout = ScreenLayout(
                                        backgroundId = currentBackgroundProperties.backgroundId,
                                        backgroundMode = currentBackgroundProperties.backgroundMode,
                                        components = null,
                                    ),
                                    secondaryScreenLayout = ScreenLayout(),
                                    // A variant borrowed from a similar one shows its ratio, which is kept
                                    wideAspect = _currentLayout.value?.layout?.wideAspect,
                                )
                            }
                        }
                        LayoutTarget.SECONDARY_SCREEN -> {
                            if (containsKey(currentVariant)) {
                                this[currentVariant]?.secondaryScreenLayout?.copy(
                                    backgroundId = currentBackgroundProperties.backgroundId,
                                    backgroundMode = currentBackgroundProperties.backgroundMode,
                                )?.let { updatedScreenLayout ->
                                    this[currentVariant]?.copy(secondaryScreenLayout = updatedScreenLayout)
                                }
                            } else {
                                UILayout(
                                    mainScreenLayout = ScreenLayout(),
                                    secondaryScreenLayout = ScreenLayout(
                                        backgroundId = currentBackgroundProperties.backgroundId,
                                        backgroundMode = currentBackgroundProperties.backgroundMode,
                                        components = null,
                                    ),
                                    wideAspect = _currentLayout.value?.layout?.wideAspect,
                                )
                            }
                        }
                    }
                    updatedLayout?.let {
                        this[currentVariant] = it
                    }
                }
            )
        }
    }

    fun resetBackgroundProperties(target: LayoutTarget) {
        val currentLayout = currentLayout.value?.layout
        when (target) {
            LayoutTarget.MAIN_SCREEN -> {
                _mainScreenBackgroundProperties.value = currentLayout?.let {
                    LayoutBackgroundProperties(currentLayout.mainScreenLayout.backgroundId, currentLayout.mainScreenLayout.backgroundMode)
                }
            }
            LayoutTarget.SECONDARY_SCREEN -> {
                _secondaryScreenBackgroundProperties.value = currentLayout?.let {
                    LayoutBackgroundProperties(currentLayout.secondaryScreenLayout.backgroundId, currentLayout.secondaryScreenLayout.backgroundMode)
                }
            }
        }
    }

    fun currentLayoutHasName(): Boolean {
        return !_currentLayoutConfiguration.value?.name.isNullOrEmpty()
    }
}

/** Puts the given components in [variant], where null keeps what it has; a variant with no layout of its own starts from [shownLayout]. */
internal fun LayoutConfiguration.withComponents(
    variant: UILayoutVariant,
    shownLayout: UILayout,
    mainScreenComponents: List<PositionedLayoutComponent>?,
    secondaryScreenComponents: List<PositionedLayoutComponent>?,
): LayoutConfiguration {
    val baseLayout = layoutVariants[variant] ?: shownLayout
    val updatedLayout = baseLayout.copy(
        mainScreenLayout = mainScreenComponents?.let { baseLayout.mainScreenLayout.copy(components = it) } ?: baseLayout.mainScreenLayout,
        secondaryScreenLayout = secondaryScreenComponents?.let { baseLayout.secondaryScreenLayout.copy(components = it) } ?: baseLayout.secondaryScreenLayout,
    )
    // A control dragged back to where it was is no change
    return if (updatedLayout == baseLayout) this else copy(layoutVariants = layoutVariants + (variant to updatedLayout))
}
