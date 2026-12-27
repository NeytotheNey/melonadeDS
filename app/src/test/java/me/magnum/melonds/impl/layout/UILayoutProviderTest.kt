package me.magnum.melonds.impl.layout

import android.content.ContextWrapper
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import me.magnum.melonds.domain.model.Point
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.layout.BackgroundMode
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutComponent
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.layout.PositionedLayoutComponent
import me.magnum.melonds.domain.model.layout.ScreenLayout
import me.magnum.melonds.domain.model.layout.UILayout
import me.magnum.melonds.domain.model.layout.UILayoutVariant
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.ui.Orientation
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.util.UUID

/** Which layout the provider gives for a configuration's system, in a landscape window at a density of 1. */
class UILayoutProviderTest {

    private val width = 900
    private val height = 411
    private val variant = UILayoutVariant(
        Point(width, height),
        Insets.Zero,
        Orientation.LANDSCAPE,
        emptyList(),
        LayoutDisplayPair(LayoutDisplay(LayoutDisplay.DEFAULT_DISPLAY_ID, LayoutDisplay.Type.BUILT_IN, width, height), null),
    )
    private val builder = DefaultLayoutBuilder { it }
    private val backgroundId = UUID.randomUUID()

    // The Context is only read for a second display, which these variants don't have
    private fun provider(configuration: LayoutConfiguration) = UILayoutProvider(DefaultLayoutProvider(ContextWrapper(null)) { it }).apply {
        updateUiSize(width, height)
        updateUiInsets(Insets.Zero)
        updateCurrentOrientation(Orientation.LANDSCAPE)
        updateFolds(emptyList())
        updateDisplays(variant.displays)
        setCurrentLayoutConfiguration(configuration)
    }

    private suspend fun UILayoutProvider.layout(): UILayout = currentLayout.filterNotNull().first().second

    private fun builtInComponents(areGameButtonsHidden: Boolean) = builder.buildGbaLayout(width, height, Insets.Zero, areGameButtonsHidden).components

    private fun configuration(system: RomSystem, layout: UILayout? = null): LayoutConfiguration {
        val variants = layout?.let { mapOf(variant to it) } ?: emptyMap()
        return LayoutConfiguration.newCustom(system).copy(id = UUID.randomUUID(), layoutVariants = variants)
    }

    @Test
    fun gbaConfigurationWithoutVariantsGivesTheBuiltInLayout() = runBlocking {
        val layout = provider(configuration(RomSystem.GBA)).layout()

        assertEquals(builtInComponents(false), layout.mainScreenLayout.components)
        assertNull(layout.mainScreenLayout.backgroundId)
        assertNull(layout.secondaryScreenLayout.components)
    }

    @Test
    fun aLayoutCanBeAskedForWithoutBeingShown() = runBlocking {
        val shown = configuration(RomSystem.DS)
        val other = configuration(RomSystem.GBA)
        val provider = provider(shown)
        val before = provider.layout()

        val layouts = provider.observeLayoutsOf(other).filterNotNull().first()

        assertEquals(variant, layouts.variant)
        assertEquals(provider(other).layout(), layouts.layout)
        assertEquals(provider(other).apply { setGameButtonsHidden(true) }.layout(), layouts.layoutWithoutButtons)
        assertEquals(before, provider.layout())
    }

    @Test
    fun hiddenButtonsChangeTheBuiltInLayout() = runBlocking {
        val provider = provider(configuration(RomSystem.GBA))

        provider.setGameButtonsHidden(true)

        assertNotEquals(builtInComponents(false), builtInComponents(true))
        assertEquals(builtInComponents(true), provider.layout().mainScreenLayout.components)
    }

    @Test
    fun expandChangesOnlyTheBuiltInGbaLayout() = runBlocking {
        val expanded = builder.buildGbaLayout(width, height, Insets.Zero, areGameButtonsHidden = false, isExpanded = true).components
        val builtIn = provider(configuration(RomSystem.GBA)).apply { setGbaExpanded(true) }
        assertNotEquals(builtInComponents(false), expanded)
        assertEquals(expanded, builtIn.layout().mainScreenLayout.components)

        val components = listOf(PositionedLayoutComponent(Rect(10, 20, 300, 200), LayoutComponent.TOP_SCREEN))
        val saved = UILayout(ScreenLayout(backgroundId, BackgroundMode.STRETCH, components), ScreenLayout())
        assertEquals(saved, provider(configuration(RomSystem.GBA, saved)).apply { setGbaExpanded(true) }.layout())

        val ds = provider(configuration(RomSystem.DS))
        val dsLayout = ds.layout()
        ds.setGbaExpanded(true)
        assertEquals(dsLayout, ds.layout())
    }

    @Test
    fun savedGbaVariantIsShownAsSaved() = runBlocking {
        val components = listOf(PositionedLayoutComponent(Rect(10, 20, 300, 200), LayoutComponent.TOP_SCREEN))
        val saved = UILayout(ScreenLayout(backgroundId, BackgroundMode.STRETCH, components), ScreenLayout())
        val provider = provider(configuration(RomSystem.GBA, saved))

        assertEquals(saved, provider.layout())
        provider.setGameButtonsHidden(true)
        assertEquals(saved, provider.layout())
    }

    @Test
    fun backgroundOnlyGbaVariantKeepsTheBuiltInComponents() = runBlocking {
        val backgroundOnly = UILayout(ScreenLayout(backgroundId, BackgroundMode.STRETCH, null), ScreenLayout())
        val provider = provider(configuration(RomSystem.GBA, backgroundOnly))

        val layout = provider.layout()
        assertEquals(builtInComponents(false), layout.mainScreenLayout.components)
        assertEquals(backgroundId, layout.mainScreenLayout.backgroundId)
        assertEquals(BackgroundMode.STRETCH, layout.mainScreenLayout.backgroundMode)

        provider.setGameButtonsHidden(true)
        assertEquals(builtInComponents(true), provider.layout().mainScreenLayout.components)
    }

    @Test
    fun savedGbaVariantIsKeptForTheSameWindowWithASecondDisplay() = runBlocking {
        val components = listOf(
            PositionedLayoutComponent(Rect(10, 20, 300, 200), LayoutComponent.TOP_SCREEN),
            PositionedLayoutComponent(Rect(400, 250, 100, 100), LayoutComponent.DPAD),
        )
        val saved = UILayout(ScreenLayout(backgroundId, BackgroundMode.STRETCH, components), ScreenLayout(components = emptyList()))
        val provider = provider(configuration(RomSystem.GBA, saved))

        provider.updateDisplays(variant.displays.copy(secondaryScreenDisplay = LayoutDisplay(2, LayoutDisplay.Type.EXTERNAL, 1920, 1080)))

        assertEquals(saved, provider.layout())
    }

    @Test
    fun dsConfigurationIgnoresTheHiddenButtons() = runBlocking {
        val provider = provider(configuration(RomSystem.DS))
        val emissions = mutableListOf<UILayout>()
        val collector = launch { provider.currentLayout.filterNotNull().collect { emissions.add(it.second) } }
        delay(200)

        provider.setGameButtonsHidden(true)
        delay(200)
        assertEquals(1, emissions.size)

        // A new configuration still goes through while the flag is set
        provider.setCurrentLayoutConfiguration(configuration(RomSystem.DS))
        delay(200)
        assertEquals(2, emissions.size)
        collector.cancel()
    }
}
