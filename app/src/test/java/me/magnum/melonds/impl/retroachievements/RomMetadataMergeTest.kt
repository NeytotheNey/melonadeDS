package me.magnum.melonds.impl.retroachievements

import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameAchievementCounts
import me.magnum.melonds.database.entities.retroachievements.RAGameEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameHashEntity
import me.magnum.melonds.database.entities.retroachievements.RAGameMetadataEntity
import me.magnum.melonds.database.entities.retroachievements.RAManualMatchEntity
import me.magnum.melonds.domain.model.rom.LibretroField
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomMetadataFetchStatus
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.impl.libretro.LibretroArt
import me.magnum.melonds.impl.libretro.LibretroArtKind
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

class RomMetadataMergeTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val banner = RomLibraryMetadata.fromBanner("Banner Publisher")
    private val game = RAGameEntity(1, null, "RA Title", "https://media.retroachievements.org/Images/1.png")

    private fun row(
        publisher: String? = "RA Publisher",
        developer: String? = "RA Developer",
        genre: String? = "RPG",
        released: String? = "2009-03-01",
        status: Int = RAGameMetadataEntity.STATUS_OK,
    ) = RAGameMetadataEntity(1, publisher, developer, genre, released, "day", "/Images/2.png", null, null, null, 0, status)

    private fun boxArt(path: String) = RetroAchievementsArt(RetroAchievementsArtKind.BOX_ART, File(path))

    private fun merge(
        banner: RomLibraryMetadata = this.banner,
        game: RAGameEntity? = null,
        row: RAGameMetadataEntity? = null,
        artFile: File? = null,
        hasAchievements: Boolean = false,
    ) = mergeRomMetadata(banner, game, row, artFile?.let { RetroAchievementsArt(RetroAchievementsArtKind.BOX_ART, it) }, RAGameAchievementCounts(1, 10, 0, false).takeIf { hasAchievements })

    @Test
    fun noRetroAchievementsDataLeavesTheBannerOnly() {
        val merged = merge()

        assertEquals(RomLibraryMetadata(publisher = "Banner Publisher"), merged)
        assertNull(merged.tileImage)
        assertEquals("Banner Publisher", merged.caption())
    }

    @Test
    fun aBlankBannerMeansNoPublisher() {
        val merged = merge(banner = RomLibraryMetadata.fromBanner("  "))

        assertNull(merged.publisher)
        assertNull(merged.caption())
        assertNull(merged.details())
    }

    @Test
    fun theConnectApiGameAddsTitleAndIconOnly() {
        val merged = merge(game = game)

        assertEquals("RA Title", merged.title)
        assertEquals(game.icon, merged.gameIconUrl)
        assertEquals(game.icon, merged.tileImage)
        assertEquals("Banner Publisher", merged.publisher)
        assertNull(merged.developer)
        assertNull(merged.releaseYear)
    }

    @Test
    fun aMalformedIconIsDropped() {
        assertNull(merge(game = game.copy(icon = "not a url")).gameIconUrl)
        assertNull(merge(game = game.copy(icon = "")).gameIconUrl)
    }

    @Test
    fun aBlankTitleIsDropped() {
        assertNull(merge(game = game.copy(title = " ")).title)
    }

    @Test
    fun webApiFieldsWinOverTheBanner() {
        val merged = merge(row = row())

        assertEquals("RA Publisher", merged.publisher)
        assertEquals("RA Developer", merged.developer)
        assertEquals("RPG", merged.genre)
        assertEquals(2009, merged.releaseYear)
        assertEquals("RA Publisher · 2009", merged.caption())
    }

    @Test
    fun blankWebApiFieldsFallBackOrStayNull() {
        val merged = merge(row = row(publisher = "  ", developer = "", genre = null, released = null))

        assertEquals("Banner Publisher", merged.publisher)
        assertNull(merged.developer)
        assertNull(merged.genre)
        assertNull(merged.releaseYear)
        assertEquals("Banner Publisher", merged.caption())
    }

    @Test
    fun aRowWhoseRefreshFailedStillShowsItsData() {
        val merged = merge(row = row(status = RAGameMetadataEntity.STATUS_FAILED))

        assertEquals("RA Publisher", merged.publisher)
        assertEquals(2009, merged.releaseYear)
    }

    @Test
    fun anEmptyNotFoundRowChangesNothing() {
        val emptyRow = RAGameMetadataEntity(1, null, null, null, null, null, null, null, null, null, 0, RAGameMetadataEntity.STATUS_NOT_FOUND)

        assertEquals(
            RomLibraryMetadata(publisher = "Banner Publisher", fetchStatus = RomMetadataFetchStatus.NOT_FOUND, fetchedAt = 0),
            merge(row = emptyRow),
        )
    }

    @Test
    fun downloadedArtWinsOverTheIcon() {
        val art = File("1_box_art.png")

        assertEquals(art, merge(game = game, artFile = art).tileImage)
    }

    @Test
    fun artDownloadedAgainToTheSamePathCanBeToldApart() {
        val art = temporaryFolder.newFile("1_box_art.png")
        art.setLastModified(1_000_000)
        val first = merge(artFile = art)

        art.setLastModified(2_000_000)
        val second = merge(artFile = art)

        assertEquals(first.artFile, second.artFile)
        assertNotEquals(first.artModifiedAt, second.artModifiedAt)
        assertNull(merge().artModifiedAt)
    }

    @Test
    fun achievementsComeFromTheFlagPassedIn() {
        assertTrue(merge(hasAchievements = true).hasAchievements)
        assertFalse(merge(game = game, row = row()).hasAchievements)
    }

    @Test
    fun releaseYearsAreReadFromEveryGranularity() {
        assertEquals(2009, parseReleaseYear("2009-03-01"))
        assertEquals(2009, parseReleaseYear("2009-03"))
        assertEquals(2009, parseReleaseYear("2009"))
        assertEquals(2009, parseReleaseYear(" 2009-03-01 00:00:00 "))
    }

    @Test
    fun releaseDatesWeCannotReadGiveNoYear() {
        assertNull(parseReleaseYear(""))
        assertNull(parseReleaseYear("March 2009"))
        assertNull(parseReleaseYear("200"))
        assertNull(parseReleaseYear("20090301"))
    }

    @Test
    fun aSnapshotLooksGamesUpByHashAndAddsTheBanner() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = listOf(RAGameHashEntity("hash", 1), RAGameHashEntity("other-dump", 1), RAGameHashEntity("no-publisher", 2)),
            games = listOf(game),
            gameMetadata = listOf(row(), row(publisher = " ", developer = null, genre = null, released = null).copy(gameId = 2)),
            achievementCounts = mapOf(1L to RAGameAchievementCounts(1, 10, 0, false)),
            art = mapOf(1L to boxArt("1_box_art.png")),
        )

        val found = snapshot.metadataFor("hash", "Banner Publisher")
        assertEquals("RA Publisher", found.publisher)
        assertEquals("RA Title", found.title)
        assertEquals(File("1_box_art.png"), found.artFile)
        assertTrue(found.hasAchievements)
        assertEquals(found, snapshot.metadataFor("other-dump", ""))

        val blankPublisher = snapshot.metadataFor("no-publisher", "Banner Publisher")
        assertEquals("Banner Publisher", blankPublisher.publisher)
        assertFalse(blankPublisher.hasAchievements)
    }

    @Test
    fun theReleaseDateAndItsGranularityComeThroughAsTheyAre() {
        val merged = merge(row = row())

        assertEquals("2009-03-01", merged.released)
        assertEquals("day", merged.releasedGranularity)
    }

    @Test
    fun theFetchStatusAndTimeComeFromTheRow() {
        assertEquals(RomMetadataFetchStatus.OK, merge(row = row()).fetchStatus)
        assertEquals(RomMetadataFetchStatus.NOT_FOUND, merge(row = row(status = RAGameMetadataEntity.STATUS_NOT_FOUND)).fetchStatus)
        assertEquals(RomMetadataFetchStatus.FAILED, merge(row = row(status = RAGameMetadataEntity.STATUS_FAILED)).fetchStatus)
        assertEquals(0L, merge(row = row()).fetchedAt)
        assertNull(merge().fetchStatus)
        assertNull(merge().fetchedAt)
    }

    @Test
    fun earnedAchievementsAreOnlyKnownOnceTheUserDataWasFetched() {
        val known = mergeRomMetadata(banner, null, null, null, RAGameAchievementCounts(1, 42, 0, isUserDataKnown = true))
        val unknown = mergeRomMetadata(banner, null, null, null, RAGameAchievementCounts(1, 42, 0, isUserDataKnown = false))

        assertTrue(known.hasAchievements)
        assertEquals(42, known.achievementsInSet)
        assertEquals(0, known.achievementsEarned)
        assertEquals(42, unknown.achievementsInSet)
        assertNull(unknown.achievementsEarned)
    }

    @Test
    fun aSnapshotKnowsWhichHashesTheLibraryLacks() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = emptyList(),
            games = emptyList(),
            gameMetadata = emptyList(),
            achievementCounts = emptyMap(),
            art = emptyMap(),
            unmatchedRomHashes = setOf("unknown"),
        )

        assertTrue(snapshot.isUnmatched("unknown"))
        assertFalse(snapshot.isUnmatched("anything else"))
        assertFalse(RomMetadataSnapshot.EMPTY.isUnmatched("unknown"))
    }

    @Test
    fun aSnapshotGivesTheSameInstanceForTheSameGame() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = listOf(RAGameHashEntity("hash", 1), RAGameHashEntity("no-publisher", 2)),
            games = listOf(game),
            gameMetadata = listOf(row(), row(publisher = " ", developer = null, genre = null, released = null).copy(gameId = 2)),
            achievementCounts = emptyMap(),
            art = emptyMap(),
        )

        assertSame(snapshot.metadataFor("hash", "Banner"), snapshot.metadataFor("hash", "Banner"))
        assertSame(snapshot.metadataFor("no-publisher", "Banner"), snapshot.metadataFor("no-publisher", "Banner"))
        assertSame(snapshot.metadataFor("unknown", "Banner"), snapshot.metadataFor("unknown", "Banner"))
        assertEquals("Other", snapshot.metadataFor("unknown", "Other").publisher)
    }

    @Test
    fun aSnapshotKnowsNothingOfOtherRomsBeyondTheirBanner() {
        assertEquals(RomLibraryMetadata(publisher = "Banner"), RomMetadataSnapshot.EMPTY.metadataFor("hash", "Banner"))
        assertEquals(RomLibraryMetadata(), RomMetadataSnapshot.EMPTY.metadataFor("", " "))
    }

    @Test
    fun detailsSkipADeveloperThatRepeatsThePublisher() {
        val metadata = RomLibraryMetadata(publisher = "Same", developer = "Same", genre = "RPG", releaseYear = 2009)

        assertEquals("Same · RPG · 2009", metadata.details())
    }

    @Test
    fun detailsListEverythingKnown() {
        val metadata = RomLibraryMetadata(publisher = "Publisher", developer = "Developer", genre = "RPG", releaseYear = 2009)

        assertEquals("Publisher · Developer · RPG · 2009", metadata.details())
    }

    @Test
    fun aManualMatchShowsThePickedGameInsteadOfTheHashLibrarysOne() {
        val picked = row().copy(gameId = 2, publisher = "Picked Publisher")
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = listOf(RAGameHashEntity("hash", 1)),
            games = listOf(game),
            gameMetadata = listOf(row(), picked),
            achievementCounts = emptyMap(),
            art = mapOf(1L to boxArt("1_box_art.png"), 2L to boxArt("2_box_art.png")),
            manualMatches = listOf(RAManualMatchEntity("hash", 2, "Picked Title")),
        )

        val found = snapshot.metadataFor("hash", "Banner Publisher")
        assertTrue(found.isManualMatch)
        assertEquals("Picked Title", found.manualMatchTitle)
        assertNull(found.title)
        assertEquals("Picked Publisher", found.publisher)
        assertEquals(File("2_box_art.png"), found.artFile)
    }

    @Test
    fun aManualMatchOfAnUnregisteredHashHasNoAchievementsEvenWhenThePickedGameHasThem() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = emptyList(),
            games = listOf(game),
            gameMetadata = emptyList(),
            achievementCounts = mapOf(1L to RAGameAchievementCounts(1, 10, 0, false)),
            art = emptyMap(),
            manualMatches = listOf(RAManualMatchEntity("hack", 1, "Picked Title")),
        )

        val found = snapshot.metadataFor("hack", "")
        assertEquals("RA Title", found.title)
        assertFalse(found.hasAchievements)
        assertNull(found.achievementsInSet)
    }

    @Test
    fun aManualMatchKeepsTheAchievementsOfTheRomsOwnHash() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = emptyList(),
            games = emptyList(),
            gameMetadata = emptyList(),
            achievementCounts = mapOf(1L to RAGameAchievementCounts(1, 10, 3, true), 2L to RAGameAchievementCounts(2, 50, 0, true)),
            art = emptyMap(),
            manualMatches = listOf(RAManualMatchEntity("hash", 2, "Picked Title")),
            manualMatchLibraryEntries = listOf(RAGameHashEntity("hash", 1)),
        )

        val found = snapshot.metadataFor("hash", "")
        assertTrue(found.hasAchievements)
        assertEquals(10, found.achievementsInSet)
        assertEquals(3, found.achievementsEarned)
    }

    @Test
    fun withoutItsManualMatchARomShowsTheHashLibrarysGameAgain() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = listOf(RAGameHashEntity("hash", 1)),
            games = listOf(game),
            gameMetadata = emptyList(),
            achievementCounts = emptyMap(),
            art = emptyMap(),
            manualMatches = emptyList(),
        )

        val found = snapshot.metadataFor("hash", "")
        assertFalse(found.isManualMatch)
        assertEquals("RA Title", found.title)
    }

    @Test
    fun aManualMatchWithNothingFetchedYetIsNotRetroAchievementsData() {
        val snapshot = buildRomMetadataSnapshot(
            gameHashes = emptyList(),
            games = emptyList(),
            gameMetadata = listOf(row(status = RAGameMetadataEntity.STATUS_FAILED).copy(gameId = 2, publisher = null, developer = null, genre = null, released = null, imageBoxArt = null)),
            achievementCounts = emptyMap(),
            art = emptyMap(),
            manualMatches = listOf(RAManualMatchEntity("hack", 2, "Picked Title")),
        )

        val found = snapshot.metadataFor("hack", "")
        assertTrue(found.isManualMatch)
        assertFalse(found.hasRetroAchievementsData)
        assertEquals(RomMetadataFetchStatus.FAILED, found.fetchStatus)
    }

    private val libretroGame = LibretroGameEntity("a", "Libretro Name (USA)", "Dev", "Pub", "Genre", "2007-05", "month", "About it...", matchedAt = 1)

    private fun snapshot(
        gameMetadata: List<RAGameMetadataEntity> = emptyList(),
        art: Map<Long, RetroAchievementsArt> = emptyMap(),
        libretroArtKind: LibretroArtKind? = null,
        manualMatches: List<RAManualMatchEntity> = emptyList(),
        libretroGame: LibretroGameEntity = this.libretroGame,
    ) = buildRomMetadataSnapshot(
        gameHashes = listOf(RAGameHashEntity("a", 1)).filter { gameMetadata.isNotEmpty() || art.isNotEmpty() },
        games = emptyList(),
        gameMetadata = gameMetadata,
        achievementCounts = emptyMap(),
        art = art,
        manualMatches = manualMatches,
        libretroGames = listOf(libretroGame),
        libretroArt = libretroArtKind?.let { mapOf("Libretro Name (USA)" to LibretroArt(it, File("libretro.png"))) }.orEmpty(),
    ).metadataFor("a", "Banner Publisher")

    @Test
    fun libretroFillsAGameRetroAchievementsHasNothingFor() {
        val found = snapshot(libretroArtKind = LibretroArtKind.BOX_ART)

        assertNull(found.title)
        assertEquals("Pub", found.publisher)
        assertEquals("Dev", found.developer)
        assertEquals("Genre", found.genre)
        assertEquals("2007-05" to "month", found.released to found.releasedGranularity)
        assertEquals(2007, found.releaseYear)
        assertEquals("About it...", found.description)
        assertEquals("libretro.png", found.cover?.path)
        assertFalse(found.hasRetroAchievementsData)
        assertEquals(LibretroField.entries.toSet(), found.libretroFields)
    }

    @Test
    fun eachFieldComesFromRetroAchievementsThenLibretroThenTheBanner() {
        val found = snapshot(gameMetadata = listOf(row(developer = null, genre = " ")))

        assertEquals("RA Publisher", found.publisher)
        assertEquals("Dev", found.developer)
        assertEquals("Genre", found.genre)
        // The day is only true of the date it came with
        assertEquals("2009-03-01" to "day", found.released to found.releasedGranularity)
        assertEquals(setOf(LibretroField.DEVELOPER, LibretroField.GENRE, LibretroField.DESCRIPTION), found.libretroFields)
        assertTrue(found.hasRetroAchievementsData)

        assertEquals("Banner Publisher", snapshot(libretroGame = libretroGame.copy(publisher = null)).publisher)
    }

    @Test
    fun artGoesByKindAndThenBySource() {
        fun shown(retroAchievements: RetroAchievementsArtKind?, libretro: LibretroArtKind?): String? {
            val art = retroAchievements?.let { mapOf(1L to RetroAchievementsArt(it, File("ra.png"))) }.orEmpty()
            return snapshot(art = art, libretroArtKind = libretro).artFile?.path
        }

        assertEquals("ra.png", shown(RetroAchievementsArtKind.BOX_ART, LibretroArtKind.BOX_ART))
        assertEquals("libretro.png", shown(RetroAchievementsArtKind.TITLE, LibretroArtKind.BOX_ART))
        assertEquals("ra.png", shown(RetroAchievementsArtKind.TITLE, LibretroArtKind.TITLE))
        assertEquals("libretro.png", shown(RetroAchievementsArtKind.ICON, LibretroArtKind.TITLE))
        assertEquals("ra.png", shown(RetroAchievementsArtKind.ICON, null))
        assertNull(shown(null, null))
    }

    @Test
    fun aGameIconIsNoCover() {
        val icon = snapshot(art = mapOf(1L to RetroAchievementsArt(RetroAchievementsArtKind.ICON, File("ra.png"))))
        val overIcon = snapshot(art = mapOf(1L to RetroAchievementsArt(RetroAchievementsArtKind.ICON, File("ra.png"))), libretroArtKind = LibretroArtKind.TITLE)

        assertNull(icon.cover)
        assertEquals("libretro.png", overIcon.cover?.path)
    }

    @Test
    fun libretroSaysNothingAboutAGamePickedByHand() {
        val found = snapshot(manualMatches = listOf(RAManualMatchEntity("a", 5, "Picked")), libretroArtKind = LibretroArtKind.BOX_ART)

        assertTrue(found.isManualMatch)
        assertFalse(found.hasLibretroData)
        assertNull(found.developer)
        assertNull(found.cover)
    }

    @Test
    fun aRomLibretroHasNoMatchForStaysAsItWas() {
        assertEquals(banner, snapshot(libretroGame = LibretroGameEntity("a", null, matchedAt = 1)))
    }
}
