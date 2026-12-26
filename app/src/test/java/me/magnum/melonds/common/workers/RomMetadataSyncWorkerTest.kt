package me.magnum.melonds.common.workers

import android.content.ContextWrapper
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

    private fun runWorker(answer: Boolean?): ListenableWorker.Result {
        val workerFactory = object : WorkerFactory() {
            override fun createWorker(appContext: android.content.Context, workerClassName: String, workerParameters: WorkerParameters): ListenableWorker? = null
        }
        val parameters = WorkerParameters(
            UUID.randomUUID(), Data.EMPTY, emptyList(), WorkerParameters.RuntimeExtras(), 0, 0, { it.run() }, EmptyCoroutineContext,
            fakeOf<TaskExecutor>(), workerFactory, fakeOf<ProgressUpdater>(), fakeOf<ForegroundUpdater>(),
        )
        val keyStore = fakeOf<RAWebApiKeyStore>()
        val artStore = RetroAchievementsArtStore { null }
        val worker = RomMetadataSyncWorker(
            appContext = ContextWrapper(null),
            workerParams = parameters,
            keyStore = keyStore,
            romsRepository = fakeOf(
                mapOf(
                    "getRoms" to {
                        romReads++
                        flowOf(emptyList<Rom>())
                    },
                    "getRomScanningStatus" to { MutableStateFlow(RomScanningStatus.NOT_SCANNING) },
                ),
            ),
            retroAchievementsRepository = fakeOf(),
            raWebApi = RAWebApi(OkHttpClient(), Json, keyStore),
            gameMetadataDao = fakeOf(),
            artStore = artStore,
            settingsRepository = coverSettings(MutableStateFlow(answer)),
            libretroRomReader = LibretroRomReader(fakeOf()),
            libretroSync = LibretroSync(
                libretroGameDao = fakeOf(),
                gameMetadataDao = fakeOf(),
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
            assertEquals(ListenableWorker.Result.success(), runWorker(answer))
        }
        assertEquals(0, romReads)
    }

    @Test
    fun withAYesItLooksAtTheLibrary() {
        assertEquals(ListenableWorker.Result.success(), runWorker(true))
        assertEquals(2, romReads)
    }
}
