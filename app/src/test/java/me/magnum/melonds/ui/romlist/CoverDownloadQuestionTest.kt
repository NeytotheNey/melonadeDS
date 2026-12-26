package me.magnum.melonds.ui.romlist

import android.net.FakeUri
import androidx.work.ExistingWorkPolicy
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch
import me.magnum.melonds.domain.model.RomScanningStatus
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.impl.retroachievements.FakeWorkManager
import me.magnum.melonds.impl.retroachievements.RomMetadataSyncScheduler
import me.magnum.melonds.impl.retroachievements.coverSettings
import me.magnum.melonds.impl.retroachievements.fakeOf
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CoverDownloadQuestionTest {

    private val scope = CoroutineScope(Dispatchers.Unconfined)
    private val answer = MutableStateFlow<Boolean?>(null)
    private val rom = Rom(
        name = "Comet Courier",
        developerName = "",
        fileName = "comet.nds",
        uri = FakeUri("comet"),
        parentTreeUri = null,
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = "abc",
    )
    private val roms = MutableStateFlow(listOf(rom))
    private val scanningStatus = MutableStateFlow(RomScanningStatus.NOT_SCANNING)
    private val workManager = FakeWorkManager()
    private val settings = coverSettings(answer)

    private val question = CoverDownloadQuestion(
        settingsRepository = settings,
        romsRepository = fakeOf(mapOf("getRoms" to { roms }, "getRomScanningStatus" to { scanningStatus })),
        syncScheduler = RomMetadataSyncScheduler(settings) { workManager },
    )

    private fun isAsked(): Boolean {
        val seen = mutableListOf<Boolean>()
        scope.launch { question.shouldAsk.collect(seen::add) }.cancel()
        return seen.last()
    }

    @After
    fun tearDown() {
        scope.cancel()
    }

    @Test
    fun itIsAskedOnceTheScanFoundAGame() {
        roms.value = emptyList()
        assertFalse(isAsked())

        scanningStatus.value = RomScanningStatus.SCANNING
        roms.value = listOf(rom)
        assertFalse(isAsked())

        scanningStatus.value = RomScanningStatus.NOT_SCANNING
        assertTrue(isAsked())
    }

    @Test
    fun anAnswerInTheSettingsEndsIt() {
        listOf(true, false).forEach {
            answer.value = it
            assertFalse(isAsked())
        }
    }

    @Test
    fun closedItStaysAwayWithNoAnswer() {
        assertTrue(isAsked())

        question.close()

        assertFalse(isAsked())
        assertEquals(null, answer.value)
        assertEquals(0, workManager.cancelCount)
    }

    @Test
    fun aYesStartsTheSync() {
        question.answer(true)

        assertEquals(true, answer.value)
        assertEquals(listOf(ExistingWorkPolicy.REPLACE), workManager.enqueued)
        assertFalse(isAsked())
    }

    @Test
    fun aNoStopsTheSync() {
        question.answer(false)

        assertEquals(false, answer.value)
        assertEquals(emptyList<ExistingWorkPolicy>(), workManager.enqueued)
        assertEquals(1, workManager.cancelCount)
        assertFalse(isAsked())
    }
}
