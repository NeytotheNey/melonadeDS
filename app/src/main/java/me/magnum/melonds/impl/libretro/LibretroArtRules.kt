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
        /** The image came but couldn't be stored, as on a full disk, which says nothing about the host. */
        SAVE_FAILED,
        /** The art was cleared in the meantime, so the image isn't wanted now. */
        DISCARDED,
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
    // Those whose last try failed
    private val failedImages = mutableSetOf<Image>()
    private var isRateLimited = false

    @Volatile
    var isStopped = false
        private set

    /** Whether some image may come in another run, even if only one failed; missing ones don't count. */
    val shouldRetry: Boolean
        @Synchronized get() = isRateLimited || failedImages.isNotEmpty()

    /** Takes in what came of [image], and returns the images to remember as missing. */
    @Synchronized
    fun record(image: Image, outcome: Outcome): List<Image> {
        if (outcome == Outcome.FAILED || outcome == Outcome.SAVE_FAILED) failedImages += image else failedImages -= image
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
                if (consecutiveFailures >= MAX_CONSECUTIVE_FAILURES) isStopped = true
            }
            Outcome.RATE_LIMITED -> {
                isStopped = true
                isRateLimited = true
            }
            Outcome.SAVE_FAILED, Outcome.DISCARDED -> {}
        }
        if (!hasSavedAny) {
            return emptyList()
        }
        return heldImages.toList().also { heldImages.clear() }
    }
}
