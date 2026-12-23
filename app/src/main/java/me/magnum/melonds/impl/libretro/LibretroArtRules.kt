package me.magnum.melonds.impl.libretro

import me.magnum.melonds.database.entities.libretro.LibretroGameEntity
import me.magnum.melonds.impl.retroachievements.RetroAchievementsArtKind

/** The images to ask for of the game called [name], in order, until one comes. */
data class LibretroArtDownload(val name: String, val kinds: List<LibretroArtKind>)

/** The art to get for [games]: none with RetroAchievements box art, which [retroAchievementsArt] tells by ROM hash, and nothing on disk or known to be missing. */
fun libretroArtToDownload(
    games: List<LibretroGameEntity>,
    retroAchievementsArt: Map<String, RetroAchievementsArtKind>,
    artExists: (name: String, kind: LibretroArtKind) -> Boolean,
): List<LibretroArtDownload> {
    val gamesInNeed = games.filter { it.name != null && retroAchievementsArt[it.romHash] != RetroAchievementsArtKind.BOX_ART }
    return gamesInNeed.groupBy { it.name.orEmpty() }.mapNotNull { (name, roms) ->
        if (artExists(name, LibretroArtKind.BOX_ART)) {
            return@mapNotNull null
        }
        val kinds = buildList {
            if (roms.all { it.boxArtMissingAt == null }) add(LibretroArtKind.BOX_ART)
            // RetroAchievements' title screen goes before libretro's
            val isTitleUseful = roms.any { retroAchievementsArt[it.romHash] != RetroAchievementsArtKind.TITLE }
            if (isTitleUseful && roms.all { it.titleMissingAt == null } && !artExists(name, LibretroArtKind.TITLE)) add(LibretroArtKind.TITLE)
        }
        if (kinds.isEmpty()) null else LibretroArtDownload(name, kinds)
    }
}

/** Decides over a whole run when to stop the downloads and which images are really missing, so that a block can't mark the library. */
class LibretroArtTracker {

    enum class Outcome {
        SAVED,
        /** The host says that it has no such image. */
        MISSING,
        /** Could be this image or the whole host. */
        FAILED,
        RATE_LIMITED,
        /** Says nothing about the host, as a full disk or cleared art does. */
        INCONCLUSIVE,
    }

    data class Image(val name: String, val kind: LibretroArtKind)

    private companion object {
        const val MAX_CONSECUTIVE_FAILURES = 3
        const val MAX_MISSING_WITH_NONE_SAVED = 10
    }

    private var consecutiveFailures = 0
    private var hasSavedAny = false
    // Missing images that no saved one has vouched for yet
    private val heldImages = mutableListOf<Image>()
    private var hasFailed = false

    @Volatile
    var isStopped = false
        private set

    /** Whether another run soon is worth it; with nothing saved the next scan tries instead. */
    val shouldRetry: Boolean
        @Synchronized get() = hasFailed && hasSavedAny

    /** Takes in what came of [image], and returns the images to remember as missing. */
    @Synchronized
    fun record(image: Image, outcome: Outcome): List<Image> {
        when (outcome) {
            Outcome.SAVED -> {
                hasSavedAny = true
                consecutiveFailures = 0
            }
            Outcome.MISSING -> {
                heldImages += image
                if (!hasSavedAny && heldImages.size >= MAX_MISSING_WITH_NONE_SAVED) isStopped = true
            }
            Outcome.FAILED -> {
                consecutiveFailures++
                if (consecutiveFailures >= MAX_CONSECUTIVE_FAILURES) stopFailed()
            }
            Outcome.RATE_LIMITED -> stopFailed()
            Outcome.INCONCLUSIVE -> {}
        }
        if (!hasSavedAny) {
            return emptyList()
        }
        return heldImages.toList().also { heldImages.clear() }
    }

    private fun stopFailed() {
        isStopped = true
        hasFailed = true
    }
}
