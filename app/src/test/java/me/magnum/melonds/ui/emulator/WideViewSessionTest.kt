package me.magnum.melonds.ui.emulator

import android.content.ContextWrapper
import android.net.FakeUri
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import me.magnum.melonds.domain.model.MAX_EXPAND_BORDER
import me.magnum.melonds.domain.model.Rect
import me.magnum.melonds.domain.model.camera.GameScene
import me.magnum.melonds.domain.model.camera.GbaExpandArea
import me.magnum.melonds.domain.model.input.SoftInputBehaviour
import me.magnum.melonds.domain.model.layout.Insets
import me.magnum.melonds.domain.model.layout.LayoutConfiguration
import me.magnum.melonds.domain.model.layout.LayoutDisplay
import me.magnum.melonds.domain.model.layout.LayoutDisplayPair
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RomModsConfig
import me.magnum.melonds.domain.model.ui.Orientation
import me.magnum.melonds.domain.repositories.LayoutsRepository
import me.magnum.melonds.domain.repositories.RomsRepository
import me.magnum.melonds.domain.repositories.SettingsRepository
import me.magnum.melonds.domain.services.EmulatorManager
import me.magnum.melonds.impl.layout.DefaultLayoutProvider
import me.magnum.melonds.impl.layout.UILayoutProvider
import me.magnum.melonds.impl.roms.GbaExpandGames
import me.magnum.melonds.impl.roms.processors.RomFileProcessor
import me.magnum.melonds.impl.roms.processors.RomFileProcessorFactory
import me.magnum.melonds.impl.uridelegates.UriHandler
import me.magnum.melonds.ui.emulator.camera.WideCameraController
import me.magnum.melonds.ui.emulator.launch.ExpectedLayout
import me.magnum.melonds.ui.emulator.launch.gbaScreenRect
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.io.InputStream
import java.lang.reflect.Proxy
import java.util.UUID
import java.util.zip.CRC32

/** What reaches the core of EXPAND, from a launch to the end of the session, on a phone with the built-in GBA layout. */
class WideViewSessionTest {

    private val knownRom = "known".toByteArray()
    private val builtInLayout = LayoutConfiguration.newCustom(RomSystem.GBA).copy(id = UUID(0, 1))
    private val sentAreas = mutableListOf<GbaExpandArea>()
    private val emulatorManager = fake<EmulatorManager> { method, arguments ->
        check(method == "setGbaWideView")
        sentAreas += arguments.first() as GbaExpandArea
    }
    // A Pixel 8's density
    private val layoutProvider = UILayoutProvider(DefaultLayoutProvider(ContextWrapper(null)) { it * 2.625f }).apply { setCurrentLayoutConfiguration(builtInLayout) }

    private inline fun <reified T : Any> fake(crossinline answer: (method: String, arguments: List<Any?>) -> Any?): T {
        return Proxy.newProxyInstance(T::class.java.classLoader, arrayOf(T::class.java)) { _, method, arguments -> answer(method.name, arguments.orEmpty().toList()) } as T
    }

    private inline fun <reified T : Any> unused() = fake<T> { method, _ -> error("${T::class.java.simpleName}.$method") }

    private fun showPortrait() = layoutProvider.showWindow(1080, 2400, Orientation.PORTRAIT, Insets(0, 132, 0, 0))

    private fun showLandscape() = layoutProvider.showWindow(2400, 1080, Orientation.LANDSCAPE, Insets(132, 0, 0, 0))

    private fun UILayoutProvider.showWindow(width: Int, height: Int, orientation: Orientation, insets: Insets) {
        updateUiSize(width, height)
        updateUiInsets(insets)
        updateCurrentOrientation(orientation)
        updateFolds(emptyList())
        updateDisplays(LayoutDisplayPair(LayoutDisplay(LayoutDisplay.DEFAULT_DISPLAY_ID, LayoutDisplay.Type.BUILT_IN, width, height), null))
    }

    // One session with the parts EmulatorViewModel and EmulatorActivity give it
    private inner class Session(scope: CoroutineScope, private val romContent: ByteArray = knownRom, private val mods: RomModsConfig) {
        private val job = Job(scope.coroutineContext[Job])
        private val sessionScope = CoroutineScope(scope.coroutineContext + job)
        private val shownConfiguration = MutableStateFlow<LayoutConfiguration?>(null)
        private val isRunning = MutableStateFlow(false)
        private val romProcessor = fake<RomFileProcessor> { method, arguments ->
            check(method == "readRom")
            @Suppress("UNCHECKED_CAST")
            (arguments[1] as (InputStream) -> Any)(romContent.inputStream())
        }
        private val games = GbaExpandGames(
            fake<UriHandler> { _, _ -> null },
            fake<RomFileProcessorFactory> { _, _ -> romProcessor },
            Json,
            File("unused"),
            isExpandKnown = { crc32 -> crc32 == CRC32().apply { update(knownRom) }.value.toInt() },
        )
        val session = WideViewSession(
            unused<SettingsRepository>(), unused<LayoutsRepository>(), unused<RomsRepository>(), layoutProvider, emulatorManager, shownConfiguration, sessionScope, sessionScope,
            games,
            getLibraryRom = { null },
        )
        val cameraAreas = mutableListOf<GbaExpandArea>()
        val camera = WideCameraController(
            onCameraChanged = { _, _, _ -> },
            gameScene = { GameScene.FIELD },
            onRenderZoomNeeded = session::onWideCameraRenderZoomNeeded,
            onGbaAreaNeeded = { cameraAreas += it },
        )
        private var now = 1L

        // What the launch gives the core before the game starts, null for a game without EXPAND
        suspend fun launchGame(): GbaExpandArea? {
            val rom = Rom("Game", "", "game.gba", FakeUri("content://game.gba"), null, RomConfig(mods = mods), isDsiWareTitle = false, retroAchievementsHash = "", system = RomSystem.GBA)
            val (isExpanded, launchedRom) = session.getGbaExpandLaunch(rom)
            if (!isExpanded) {
                isRunning.value = true
                return null
            }
            val running: Flow<Unit> = isRunning.filter { it }.map { }
            session.startObservingGbaExpand(launchedRom.config.mods, observeExpectedLayout(), running)
            sessionScope.launch { session.wideCameraState.collect { camera.setState(it) } }
            return session.awaitGbaExpandArea()
        }

        private fun observeExpectedLayout() = layoutProvider.observeLayoutsOf(builtInLayout).filterNotNull().map {
            ExpectedLayout(it.layout, it.layoutWithoutButtons, SoftInputBehaviour.ALWAYS_VISIBLE, false, 256, areScreensSwapped = false, hasSecondDisplay = false, isGbaExpanded = true)
        }

        suspend fun showGame() {
            isRunning.value = true
            shownConfiguration.value = builtInLayout
            settle()
        }

        // Presents frames as the core draws them for the last area the camera asked for
        fun present(frames: Int, launchArea: GbaExpandArea) = repeat(frames) {
            val area = cameraAreas.lastOrNull() ?: launchArea
            now += 16_666_667L
            camera.onFrame(now, 240 + 2 * area.side, area.rows, 0, frameOffsetX = area.offsetX, frameOffsetY = area.offsetY)
        }

        fun end() {
            session.reset()
            sessionScope.cancel()
        }
    }

    // The layout provider holds a changed window back for 50 ms, on this same thread
    private suspend fun settle() = delay(200)

    @Test
    fun withoutACameraTheLaunchAndEachNewShapeReachTheCore() = runBlocking {
        showPortrait()
        val game = Session(this, mods = RomModsConfig(gbaExpand = true))

        // 1080x1770 above the buttons
        assertEquals(GbaExpandArea(0, 117), game.launchGame())
        settle()
        assertEquals(emptyList<GbaExpandArea>(), sentAreas)

        game.showGame()
        assertEquals(GbaExpandArea(0, 117), sentAreas.last())

        layoutProvider.setGameButtonsHidden(true)
        settle()
        assertEquals(GbaExpandArea(0, 172), sentAreas.last())
        layoutProvider.setGameButtonsHidden(false)
        settle()
        assertEquals(GbaExpandArea(0, 117), sentAreas.last())

        showLandscape()
        settle()
        assertEquals(GbaExpandArea(48, 0), sentAreas.last())
        assertNull(game.session.wideCameraState.value.settings)
        game.end()
    }

    @Test
    fun aLaunchWithTheButtonsHiddenHasTheTallerView() = runBlocking {
        showPortrait()
        layoutProvider.setGameButtonsHidden(true)
        val game = Session(this, mods = RomModsConfig(gbaExpand = true))

        assertEquals(GbaExpandArea(0, 172), game.launchGame())
        game.end()
    }

    @Test
    fun withACameraTheLaunchHasItsZoomAndTheCameraAsksForTheRest() = runBlocking {
        showLandscape()
        val game = Session(this, mods = RomModsConfig(gbaExpand = true, wideCamera = true, wideCameraZoom = 1.5f))

        // 336x160 at 1.5
        val launchArea = game.launchGame()!!
        assertEquals(GbaExpandArea(132, 40), launchArea)
        game.showGame()
        game.present(60, launchArea)
        assertEquals(launchArea, game.cameraAreas.last())

        game.camera.onSticks(1f, 0f, false)
        game.present(60, launchArea)
        // Off center, with the moving view's border
        val pannedArea = game.cameraAreas.last()
        assertEquals(GbaExpandArea(launchArea.side + MAX_EXPAND_BORDER, launchArea.rows + MAX_EXPAND_BORDER, pannedArea.offsetX), pannedArea)
        assertTrue(pannedArea.offsetX > 240)
        game.camera.onSticks(0f, 0f, false)

        // Turned, 240x394 at 1.5 keeps looking to the right, as far as that shape allows
        showPortrait()
        settle()
        game.present(120, launchArea)
        assertEquals(GbaExpandArea(61, 217, offsetX = 240), game.cameraAreas.last())
        // Only the camera knows where it looks, so nothing else may ask the core
        assertEquals(emptyList<GbaExpandArea>(), sentAreas)
        game.end()
    }

    @Test
    fun afterTheSessionNothingIsLeftOfIt() = runBlocking {
        showPortrait()
        val game = Session(this, mods = RomModsConfig(gbaExpand = true, wideCamera = true))
        game.launchGame()
        game.showGame()
        game.end()

        assertNull(game.session.awaitGbaExpandArea())
        assertNull(game.session.wideCameraState.value.settings)
        // The layouts are the plain ones again
        val layout = layoutProvider.observeLayoutsOf(builtInLayout).filterNotNull().first().layout
        assertEquals(Rect(0, 132, 1080, 720), layout.gbaScreenRect)
    }

    @Test
    fun aGameTheCoreDoesNotKnowStaysPlain() = runBlocking {
        showPortrait()
        val game = Session(this, romContent = "patched".toByteArray(), mods = RomModsConfig(gbaExpand = true, wideCamera = true))

        assertNull(game.launchGame())
        game.showGame()
        showLandscape()
        settle()
        assertEquals(emptyList<GbaExpandArea>(), sentAreas)
        assertNull(game.session.wideCameraState.value.settings)
        game.end()
    }

    @Test
    fun aKnownGameWithTheSwitchOffStaysPlain() = runBlocking {
        showPortrait()
        val game = Session(this, mods = RomModsConfig(wideCamera = true))

        assertNull(game.launchGame())
        game.showGame()
        assertEquals(emptyList<GbaExpandArea>(), sentAreas)
        game.end()
    }
}
