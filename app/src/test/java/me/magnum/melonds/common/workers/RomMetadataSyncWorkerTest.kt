package me.magnum.melonds.common.workers

import android.content.ContextWrapper
import android.net.FakeUri
import androidx.work.Data
import androidx.work.ForegroundUpdater
import androidx.work.ListenableWorker
import androidx.work.ProgressUpdater
import androidx.work.WorkerFactory
import androidx.work.WorkerParameters
import androidx.work.impl.utils.taskexecutor.TaskExecutor
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.impl.libretro.LibretroArtStore
import me.magnum.melonds.impl.libretro.LibretroDatCache
import me.magnum.melonds.impl.libretro.LibretroRomReader
import me.magnum.melonds.impl.libretro.LibretroSync
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtStore
import me.magnum.melonds.impl.retroachievements.coverSettings
import me.magnum.melonds.impl.retroachievements.fakeOf
import me.magnum.rcheevosapi.RAWebApi
import me.magnum.rcheevosapi.RAWebApiKeyStore
import okhttp3.OkHttpClient
import org.junit.Assert.assertEquals
import org.junit.Test
import java.util.UUID
import kotlin.coroutines.EmptyCoroutineContext

class RomMetadataSyncWorkerTest {

    private var romReads = 0

    private var roms = emptyList<Rom>()

    private fun runWorker(answer: MutableStateFlow<Boolean?>, onSync: () -> Unit = {}): ListenableWorker.Result {
        val workerFactory = object : WorkerFactory() {
            override fun createWorker(appContext: android.content.Context, workerClassName: String, workerParameters: WorkerParameters): ListenableWorker? = null
        }
        val parameters = WorkerParameters(
            UUID.randomUUID(), Data.EMPTY, emptyList(), WorkerParameters.RuntimeExtras(), 0, 0, { it.run() }, EmptyCoroutineContext,
            fakeOf<TaskExecutor>(), workerFactory, fakeOf<ProgressUpdater>(), fakeOf<ForegroundUpdater>(),
        )
        val keyStore = fakeOf<RAWebApiKeyStore>(mapOf("getApiKey" to { null }))
        val artStore = RetroAchievementsArtStore { null }
        val worker = RomMetadataSyncWorker(
            appContext = ContextWrapper(null),
            workerParams = parameters,
            keyStore = keyStore,
            romsRepository = fakeOf(
                mapOf(
                    "getRoms" to {
                        romReads++
                        flowOf(roms)
                    },
                    "getRomScanningStatus" to { MutableStateFlow(RomScanningStatus.NOT_SCANNING) },
                ),
            ),
            retroAchievementsRepository = fakeOf(),
            raWebApi = RAWebApi(OkHttpClient(), Json, keyStore),
            gameMetadataDao = fakeOf(),
            artStore = artStore,
            settingsRepository = coverSettings(answer),
            libretroRomReader = LibretroRomReader(fakeOf()),
            libretroSync = LibretroSync(
                libretroGameDao = fakeOf(
                    mapOf(
                        "getAll" to {
                            onSync()
                            emptyList<Any>()
                        },
                    ),
                ),
                gameMetadataDao = fakeOf(mapOf("getManualMatches" to { emptyList<Any>() })),
                datCache = LibretroDatCache({ throw AssertionError("Not used") }, download = { _, _ -> throw AssertionError("Not used") }),
                artStore = LibretroArtStore { null },
                retroAchievementsArtStore = artStore,
                downloadImage = { _, _ -> throw AssertionError("Not used") },
            ),
        )
        return runBlocking { worker.doWork() }
    }

    // Work that an earlier version queued runs without the scheduler's check
    @Test
    fun withoutAYesItEndsBeforeItLooksAtTheLibrary() {
        listOf(null, false).forEach { answer ->
            assertEquals(ListenableWorker.Result.success(), runWorker(MutableStateFlow(answer)))
        }
        assertEquals(0, romReads)
    }

    @Test
    fun withAYesItLooksAtTheLibrary() {
        assertEquals(ListenableWorker.Result.success(), runWorker(MutableStateFlow(true)))
        assertEquals(2, romReads)
    }

    @Test
    fun aNoDuringARoundEndsItBeforeTheNextOne() {
        // A GBA game, which libretro's part leaves out
        roms = listOf(
            Rom(
                name = "Comet Courier",
                developerName = "",
                fileName = "comet.gba",
                uri = FakeUri("comet"),
                parentTreeUri = null,
                config = RomConfig(),
                isDsiWareTitle = false,
                retroAchievementsHash = "abc",
                system = RomSystem.GBA,
            ),
        )
        val answer = MutableStateFlow<Boolean?>(true)

        assertEquals(ListenableWorker.Result.success(), runWorker(answer, onSync = { answer.value = false }))
        assertEquals(2, romReads)
    }
}
