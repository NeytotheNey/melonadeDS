package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.flow.shareIn
import kotlinx.coroutines.launch
import me.magnum.melonds.common.opengl.ScreenColors
import me.magnum.melonds.domain.model.RuntimeBackground
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.WidescreenLaunch
import me.magnum.melonds.domain.repositories.BackgroundRepository
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.impl.emulator.EmulatorSession
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.ui.emulator.launch.ExpectedLayout
import me.magnum.melonds.ui.emulator.lua.LuaSessionRequests
import me.magnum.melonds.ui.emulator.lua.getPlayerLayoutPicks
import me.magnum.melonds.ui.emulator.model.RuntimeInputLayoutConfiguration
import me.magnum.melonds.ui.emulator.model.RuntimeRendererConfiguration
import java.util.UUID

/** The layout, the screen backgrounds and the renderer configuration of an emulator session. */
@OptIn(ExperimentalCoroutinesApi::class)
class SessionLayouts(
    private val settingsRepository: SettingsRepository,
    private val layoutsRepository: LayoutsRepository,
    private val backgroundsRepository: BackgroundRepository,
    private val uiLayoutProvider: UILayoutProvider,
    private val emulatorSession: EmulatorSession,
    private val luaSessionRequests: LuaSessionRequests,
    viewModelScope: CoroutineScope,
    private val sessionCoroutineScope: CoroutineScope,
    private val ensureEmulatorIsRunning: () -> Flow<Unit>,
) {

    private val _layout = MutableStateFlow<LayoutConfiguration?>(null)
    val layout = _layout.asStateFlow()

    private val _currentLayout = uiLayoutProvider.currentLayout.shareIn(viewModelScope, SharingStarted.Lazily)

    private val _runtimeLayout = MutableStateFlow<RuntimeInputLayoutConfiguration?>(null)
    val runtimeLayout = _runtimeLayout.asStateFlow()

    private val _expectedLayout = MutableStateFlow<ExpectedLayout?>(null)
    /** Until a started game shows, the layout it will be shown in as far as its settings tell; the views and the core learn of it only once the game runs. */
    val expectedLayout = _expectedLayout.asStateFlow()
    // Main thread only
    private var expectedLayoutJob: Job? = null

    private val _runtimeRendererConfiguration = MutableStateFlow<RuntimeRendererConfiguration?>(null)
    val runtimeRendererConfiguration = _runtimeRendererConfiguration.asStateFlow()

    private val _mainScreenBackground = MutableStateFlow(RuntimeBackground.None)
    val mainScreenBackground = _mainScreenBackground.asStateFlow()

    private val _secondaryScreenBackground = MutableStateFlow(RuntimeBackground.None)
    val secondaryScreenBackground = _secondaryScreenBackground.asStateFlow()

    // The running ROM's own layout, or null for the global one; Game settings can change it mid-session
    private val romLayoutId = MutableStateFlow<UUID?>(null)

    /** A new session starts with no layout and no backgrounds. */
    fun reset() {
        _mainScreenBackground.value = RuntimeBackground.None
        _secondaryScreenBackground.value = RuntimeBackground.None
        _layout.value = null
        clearExpectedLayout()
    }

    /** Game settings changed the running ROM's own layout. */
    fun setRomLayoutId(layoutId: UUID?) {
        romLayoutId.value = layoutId
    }

    fun startObservingRuntimeInputLayoutConfiguration() {
        sessionCoroutineScope.launch {
            combine(
                _layout,
                _currentLayout,
                combine(settingsRepository.getSoftInputBehaviour(), settingsRepository.getControllerStyle(), ::Pair),
                settingsRepository.isTouchHapticFeedbackEnabled(),
                settingsRepository.getSoftInputOpacity(),
            ) { layoutConfiguration, variant, (softInputBehaviour, controllerStyle), isHapticFeedbackEnabled, inputOpacity ->
                val layout = variant?.second
                if (layoutConfiguration == null || layout == null) {
                    null
                } else {
                    val opacity = if (layoutConfiguration.useCustomOpacity) {
                        layoutConfiguration.opacity
                    } else {
                        inputOpacity
                    }

                    RuntimeInputLayoutConfiguration(
                        softInputBehaviour = softInputBehaviour,
                        controllerStyle = controllerStyle,
                        softInputOpacity = opacity,
                        isHapticFeedbackEnabled = isHapticFeedbackEnabled,
                        layoutOrientation = layoutConfiguration.orientation,
                        layout = layout,
                        areButtonsSwapped = layoutConfiguration.areButtonsSwapped,
                        isWideLayout = layoutConfiguration.isWide,
                    )
                }
            }.collect(_runtimeLayout)
        }
    }

    fun startObservingMainScreenBackground() {
        sessionCoroutineScope.launch {
            combine(_currentLayout, ensureEmulatorIsRunning()) { variant, _ ->
                val layout = variant?.second
                if (layout == null) {
                    RuntimeBackground.None
                } else {
                    loadBackground(layout.mainScreenLayout.backgroundId, layout.mainScreenLayout.backgroundMode)
                }
            }.collect(_mainScreenBackground)
        }
    }

    fun startObservingSecondaryScreenBackground() {
        sessionCoroutineScope.launch {
            combine(_currentLayout, ensureEmulatorIsRunning()) { variant, _ ->
                val layout = variant?.second
                if (layout == null) {
                    RuntimeBackground.None
                } else {
                    loadBackground(layout.secondaryScreenLayout.backgroundId, layout.secondaryScreenLayout.backgroundMode)
                }
            }.collect(_secondaryScreenBackground)
        }
    }

    /** [widescreenLaunch] names the wide layout used in place of the ROM's own while widescreen is on; [areScreensSwapped] is how the game starts, and [isGbaExpanded] is for a GBA game with EXPAND. */
    fun startObservingLayoutForRom(rom: Rom, widescreenLaunch: WidescreenLaunch, areScreensSwapped: Boolean, isGbaExpanded: Boolean) {
        romLayoutId.value = rom.config.layoutId
        val wideLayoutFlow = widescreenLaunch.wideLayoutId?.let { observeLayout(it, rom.system) }
        val romLayoutFlows = romLayoutId.map { id -> id?.let { observeLayout(it, rom.system) } }
        val playerLayoutFlow = getPlayerLayout(wideLayoutFlow, romLayoutFlows, getGlobalLayoutFlow(rom.system))

        startObservingExpectedLayout(playerLayoutFlow, widescreenLaunch, areScreensSwapped, isGbaExpanded)

        // The player picking another layout by hand wins over the scripts, like a screen swap does
        sessionCoroutineScope.launch {
            getPlayerLayoutPicks(wideLayoutFlow, romLayoutFlows, settingsRepository.observeSelectedLayoutId(rom.system)).collect {
                luaSessionRequests.onPlayerChangedLayout()
            }
        }

        // The layouts that exist, so a script asking for a deleted one changes nothing
        luaSessionRequests.existingLayoutIds = null
        sessionCoroutineScope.launch {
            layoutsRepository.getLayouts(rom.system).collect { layouts ->
                luaSessionRequests.existingLayoutIds = layouts.mapNotNull { it.id }.toSet()
            }
        }

        // A script's layout while one holds it, or the player's if it doesn't exist
        val layoutFlow = luaSessionRequests.layoutId.flatMapLatest { scriptLayoutId ->
            if (scriptLayoutId == null) {
                playerLayoutFlow
            } else {
                observeLayout(scriptLayoutId, rom.system)
                    .onCompletion { cause ->
                        if (cause == null) {
                            emitAll(playerLayoutFlow)
                        }
                    }
            }
        }

        sessionCoroutineScope.launch {
            combine(layoutFlow, ensureEmulatorIsRunning()) { layout, _ ->
                layout
            }.collect(_layout)
        }
    }

    /** Works out [expectedLayout] from the settings of the game that starts, until [clearExpectedLayout]. */
    private fun startObservingExpectedLayout(
        playerLayout: Flow<LayoutConfiguration>,
        widescreenLaunch: WidescreenLaunch,
        areScreensSwapped: Boolean,
        isGbaExpanded: Boolean,
    ) {
        clearExpectedLayout()
        expectedLayoutJob = sessionCoroutineScope.launch {
            playerLayout.flatMapLatest { configuration ->
                combine(uiLayoutProvider.observeLayoutsOf(configuration), settingsRepository.getSoftInputBehaviour()) { layouts, softInputBehaviour ->
                    layouts?.takeIf { configuration.keepsOrientation(it.variant.orientation) }?.let {
                        ExpectedLayout(
                            layout = it.layout,
                            layoutWithoutButtons = it.layoutWithoutButtons,
                            softInputBehaviour = softInputBehaviour,
                            isWideLayout = configuration.isWide,
                            viewWidth = widescreenLaunch.getViewWidth(configuration, it.layout),
                            areScreensSwapped = areScreensSwapped,
                            hasSecondDisplay = it.variant.displays.secondaryScreenDisplay != null,
                            isGbaExpanded = isGbaExpanded,
                        )
                    }
                }
            }.collect(_expectedLayout)
        }
    }

    /** The game shows, so nothing needs to know any more where it was going to. */
    fun clearExpectedLayout() {
        expectedLayoutJob?.cancel()
        expectedLayoutJob = null
        _expectedLayout.value = null
    }

    // A layout with an orientation of its own can turn the window when the game runs, and then nothing worked out before fits
    private fun LayoutConfiguration.keepsOrientation(windowOrientation: Orientation): Boolean = when (orientation) {
        LayoutConfiguration.LayoutOrientation.FOLLOW_SYSTEM -> true
        LayoutConfiguration.LayoutOrientation.PORTRAIT -> windowOrientation == Orientation.PORTRAIT
        LayoutConfiguration.LayoutOrientation.LANDSCAPE -> windowOrientation == Orientation.LANDSCAPE
    }

    fun startObservingRendererConfiguration() {
        sessionCoroutineScope.launch {
            settingsRepository.observeRenderConfiguration().collectLatest {
                _runtimeRendererConfiguration.value = RuntimeRendererConfiguration(
                    it.videoFiltering,
                    // Deband smooths the DS's 6-bit 3D colour steps; on GBA pixel art it erases close-coloured tile detail
                    it.deband && !emulatorSession.isGbaSession(),
                    when {
                        it.gbaScreenColors && emulatorSession.isGbaSession() -> ScreenColors.GBA
                        it.dsScreenColors -> ScreenColors.DS
                        else -> ScreenColors.NONE
                    },
                    it.screenShadow,
                    it.resolutionScaling,
                )
            }
        }
    }

    fun startObservingLayoutForFirmware() {
        _layout.value = null

        sessionCoroutineScope.launch {
            combine(getGlobalLayoutFlow(RomSystem.DS), ensureEmulatorIsRunning()) { layout, _ ->
                layout
            }.collect(_layout)
        }
    }

    private suspend fun loadBackground(backgroundId: UUID?, mode: BackgroundMode): RuntimeBackground {
        return if (backgroundId == null) {
            RuntimeBackground(null, mode)
        } else {
            val background = backgroundsRepository.getBackground(backgroundId)
            RuntimeBackground(background, mode)
        }
    }

    private fun getGlobalLayoutFlow(system: RomSystem): Flow<LayoutConfiguration> {
        return settingsRepository.observeSelectedLayoutId(system)
            .flatMapLatest {
                observeLayout(it, system)
                    .onCompletion {
                        emitAll(layoutsRepository.observeLayout(LayoutConfiguration.defaultId(system)))
                    }
            }
    }

    // A stored id can name a layout of the other system, which counts as missing so the fallback applies
    private fun observeLayout(id: UUID, system: RomSystem): Flow<LayoutConfiguration> {
        return layoutsRepository.observeLayout(id).whileOfSystem(system)
    }
}
