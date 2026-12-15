package me.magnum.melonds.ui.emulator

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.onCompletion
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID

class LayoutOfSystemTest {

    private val gbaLayout = LayoutConfiguration.newCustom(RomSystem.GBA).copy(id = UUID.randomUUID())
    private val dsLayout = LayoutConfiguration.newCustom(RomSystem.DS).copy(id = UUID.randomUUID())
    private val dsFallback = LayoutConfiguration.newCustom(RomSystem.DS).copy(id = LayoutConfiguration.DEFAULT_ID)

    // Like the repository's flow, which only ends when the layout is deleted
    private fun observed(layout: LayoutConfiguration) = flow {
        emit(layout)
        awaitCancellation()
    }

    @Test
    fun aLayoutOfTheOtherSystemGivesTheFallback() = runBlocking {
        val layouts = observed(gbaLayout).whileOfSystem(RomSystem.DS).onCompletion { emitAll(flowOf(dsFallback)) }

        assertEquals(listOf(dsFallback), withTimeout(1000) { layouts.toList() })
    }

    @Test
    fun aLayoutOfTheOtherSystemEndsTheFlow() = runBlocking {
        // getPlayerLayoutPicks waits for the ROM's layout flow to end before it listens to the player's picks
        assertEquals(emptyList<LayoutConfiguration>(), withTimeout(1000) { observed(dsLayout).whileOfSystem(RomSystem.GBA).toList() })
    }

    @Test
    fun aLayoutOfTheSameSystemGoesThrough() = runBlocking {
        assertEquals(dsLayout, withTimeout(1000) { observed(dsLayout).whileOfSystem(RomSystem.DS).first() })
        assertEquals(listOf(gbaLayout), withTimeout(1000) { observed(gbaLayout).whileOfSystem(RomSystem.GBA).take(1).toList() })
    }

    // The layouts shown for each own layout the ROM gets in turn, null being the global one
    private fun shownLayouts(wideLayout: Flow<LayoutConfiguration>?, vararg romLayouts: Flow<LayoutConfiguration>?) = runBlocking {
        val romLayout = MutableStateFlow(romLayouts.first())
        val shown = mutableListOf<LayoutConfiguration>()
        val job = launch(Dispatchers.Unconfined) {
            getPlayerLayout(wideLayout, romLayout, observed(dsFallback)).onEach { shown.add(it) }.collect { }
        }
        romLayouts.drop(1).forEach { romLayout.value = it }
        job.cancel()
        shown
    }

    @Test
    fun theRomsNewLayoutShowsDuringTheGame() {
        assertEquals(listOf(dsFallback, dsLayout, dsFallback), shownLayouts(null, null, observed(dsLayout), null))
    }

    @Test
    fun aDeletedRomLayoutGivesTheGlobalOne() {
        assertEquals(listOf(dsLayout, dsFallback), shownLayouts(null, flowOf(dsLayout)))
    }

    @Test
    fun theWideLayoutOfTheLaunchWinsOverTheRomsNewLayout() {
        val wideLayout = LayoutConfiguration.newCustom(RomSystem.DS).copy(id = UUID.randomUUID())

        assertEquals(listOf(wideLayout), shownLayouts(observed(wideLayout), null, observed(dsLayout)))
        // Once it is deleted, the ROM's newest layout shows
        assertEquals(listOf(wideLayout, dsFallback, dsLayout), shownLayouts(flowOf(wideLayout), null, observed(dsLayout)))
    }
}
