package me.magnum.melonds.impl.retroachievements

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import me.magnum.melonds.database.entities.retroachievements.RAGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameHashEntity
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.impl.libretro.LibretroArtStore
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Test

class RoomRomMetadataRepositoryTest {

    private val scope = CoroutineScope(Dispatchers.Default)
    private val icon = "https://media.retroachievements.org/Images/000123.png"
    private val answer = MutableStateFlow<Boolean?>(null)

    private val repository = RoomRomMetadataRepository(
        gameMetadataDao = fakeOf(
            mapOf(
                "observeSourceTables" to { flowOf(1L) },
                "getHashesOfKnownGames" to { listOf(RAGameHashEntity("hash", 1)) },
                "getGamesWithoutRichPresence" to { listOf(RAGameEntity(1, null, "Comet Courier", icon)) },
                "getManualMatches" to { emptyList<Any>() },
                "getAllMetadata" to { emptyList<Any>() },
                "getAchievementCounts" to { emptyList<Any>() },
                "getLibraryEntriesOfManualMatches" to { emptyList<Any>() },
            ),
        ),
        libretroGameDao = fakeOf(mapOf("observeTable" to { flowOf(true) }, "getAll" to { emptyList<Any>() })),
        artStore = RetroAchievementsArtStore { null },
        libretroArtStore = LibretroArtStore { null },
        romsRepository = fakeOf(mapOf("getRoms" to { flowOf(emptyList<Rom>()) })),
        settingsRepository = coverSettings(answer),
        scope = scope,
    )

    @After
    fun tearDown() {
        scope.cancel()
    }

    // The icon stays in every case, as it can still come from the cache
    @Test
    fun aRemoteIconMayOnlyBeDownloadedWithAYes(): Unit = runBlocking {
        val withoutAnswer = withTimeout(10_000) { repository.romMetadata.first { it.metadataFor("hash", "").title != null } }
        assertEquals(false, withoutAnswer.metadataFor("hash", "").canDownloadGameIcon)
        assertEquals(icon, withoutAnswer.metadataFor("hash", "").gameIconUrl)

        listOf(true, false).forEach { isYes ->
            answer.value = isYes
            val metadata = withTimeout(10_000) { repository.romMetadata.first { it.metadataFor("hash", "").canDownloadGameIcon == isYes } }
            assertEquals(icon, metadata.metadataFor("hash", "").gameIconUrl)
        }
    }
}
