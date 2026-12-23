package me.magnum.melonds.impl.libretro

import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.impl.libretro.LibretroArtTracker.Image
import me.magnum.melonds.impl.libretro.LibretroArtTracker.Outcome
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtKind
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LibretroArtRulesTest {

    private val tracker = LibretroArtTracker()

    private fun image(name: String) = Image(name, LibretroArtKind.BOX_ART)

    private fun game(hash: String, name: String?, boxArtMissingAt: Long? = null, titleMissingAt: Long? = null) =
        LibretroGameEntity(hash, name, matchedAt = 1, boxArtMissingAt = boxArtMissingAt, titleMissingAt = titleMissingAt)

    private fun kinds(game: LibretroGameEntity, retroAchievementsKind: RetroAchievementsArtKind? = null, onDisk: LibretroArtKind? = null): List<LibretroArtKind> {
        val retroAchievementsArt = retroAchievementsKind?.let { mapOf(game.romHash to it) }.orEmpty()
        return libretroArtToDownload(listOf(game), retroAchievementsArt) { _, kind -> kind == onDisk }.singleOrNull()?.kinds.orEmpty()
    }

    @Test
    fun boxArtIsAskedForFirstAndThenTheTitleScreen() {
        assertEquals(listOf(LibretroArtKind.BOX_ART, LibretroArtKind.TITLE), kinds(game("a", "A")))
        assertEquals(listOf(LibretroArtKind.BOX_ART, LibretroArtKind.TITLE), kinds(game("a", "A"), RetroAchievementsArtKind.ICON))
    }

    @Test
    fun nothingIsAskedForWithoutAMatchOrWithBoxArt() {
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", null)))
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", "A"), RetroAchievementsArtKind.BOX_ART))
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", "A"), onDisk = LibretroArtKind.BOX_ART))
    }

    @Test
    fun aRetroAchievementsTitleScreenLeavesOnlyBoxArtToAskFor() {
        assertEquals(listOf(LibretroArtKind.BOX_ART), kinds(game("a", "A"), RetroAchievementsArtKind.TITLE))
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", "A", boxArtMissingAt = 5), RetroAchievementsArtKind.TITLE))
    }

    @Test
    fun imagesKnownToBeMissingAreNotAskedForAgain() {
        assertEquals(listOf(LibretroArtKind.TITLE), kinds(game("a", "A", boxArtMissingAt = 5)))
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", "A", boxArtMissingAt = 5, titleMissingAt = 5)))
        assertEquals(emptyList<LibretroArtKind>(), kinds(game("a", "A", boxArtMissingAt = 5), onDisk = LibretroArtKind.TITLE))
    }

    @Test
    fun twoRomsOfOneGameShareADownload() {
        val downloads = libretroArtToDownload(listOf(game("a", "A"), game("b", "A")), mapOf("a" to RetroAchievementsArtKind.BOX_ART)) { _, _ -> false }

        assertEquals(listOf(LibretroArtDownload("A", listOf(LibretroArtKind.BOX_ART, LibretroArtKind.TITLE))), downloads)
    }

    @Test
    fun missingImagesAreRememberedOnlyOnceOneWasSaved() {
        assertEquals(emptyList<Image>(), tracker.record(image("a"), Outcome.MISSING))
        assertEquals(emptyList<Image>(), tracker.record(image("b"), Outcome.FAILED))
        assertEquals(listOf(image("a")), tracker.record(image("c"), Outcome.SAVED))
        assertEquals(listOf(image("d")), tracker.record(image("d"), Outcome.MISSING))
    }

    @Test
    fun tenMissingWithNoneSavedStopTheRun() {
        repeat(9) { tracker.record(image("$it"), Outcome.MISSING) }
        assertFalse(tracker.isStopped)

        assertEquals(emptyList<Image>(), tracker.record(image("9"), Outcome.MISSING))
        assertTrue(tracker.isStopped)
        assertFalse(tracker.shouldRetry)
    }

    @Test
    fun anyNumberCanBeMissingOnceOneWasSaved() {
        tracker.record(image("a"), Outcome.SAVED)
        repeat(50) { tracker.record(image("$it"), Outcome.MISSING) }

        assertFalse(tracker.isStopped)
    }

    @Test
    fun threeOtherFailuresInARowStopTheRunAndRetryLater() {
        tracker.record(image("a"), Outcome.SAVED)
        repeat(2) { tracker.record(image("$it"), Outcome.FAILED) }
        tracker.record(image("b"), Outcome.SAVED)
        repeat(2) { tracker.record(image("$it"), Outcome.FAILED) }
        assertFalse(tracker.isStopped)

        tracker.record(image("c"), Outcome.FAILED)
        assertTrue(tracker.isStopped)
        assertTrue(tracker.shouldRetry)
    }

    @Test
    fun aRateLimitStopsTheRunAtOnce() {
        tracker.record(image("a"), Outcome.RATE_LIMITED)

        assertTrue(tracker.isStopped)
        assertTrue(tracker.shouldRetry)
    }

    @Test
    fun oneFailureAmongSuccessesIsWorthAnotherRun() {
        tracker.record(image("a"), Outcome.FAILED)
        repeat(10) { tracker.record(image("$it"), Outcome.SAVED) }

        assertFalse(tracker.isStopped)
        assertTrue(tracker.shouldRetry)
    }

    @Test
    fun aFailureThatWasMadeUpForIsNotWorthAnotherRun() {
        listOf(Outcome.SAVED, Outcome.MISSING, Outcome.DISCARDED).forEach { outcome ->
            tracker.record(image("a"), Outcome.FAILED)
            tracker.record(image("a"), outcome)

            assertFalse("$outcome", tracker.shouldRetry)
        }
    }

    @Test
    fun missingAndClearedImagesAreNotWorthAnotherRun() {
        tracker.record(image("a"), Outcome.SAVED)
        tracker.record(image("b"), Outcome.MISSING)
        tracker.record(image("c"), Outcome.DISCARDED)

        assertFalse(tracker.shouldRetry)
    }

    @Test
    fun aFullDiskSaysNothingAboutTheHost() {
        repeat(20) { tracker.record(image("$it"), Outcome.SAVE_FAILED) }

        assertFalse(tracker.isStopped)
        assertTrue(tracker.shouldRetry)
    }
}
