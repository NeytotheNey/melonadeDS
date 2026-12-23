package me.magnum.melonds.impl.libretro

import java.text.Normalizer
import java.util.Locale

private const val GAME_CODE_LENGTH = 4
private const val MIN_WORD_LENGTH = 3
private val TAGS = Regex("[(\\[][^)\\]]*[)\\]]")
private val APOSTROPHES = Regex("['\u2019]")
private val MARKS = Regex("\\p{M}+")
private val WORD_BREAKS = Regex("[^\\p{L}\\p{N}]+")
private val ODD_RELEASE = Regex("\\((?:[^()]* )?(?:Demo|Kiosk|Beta|Proto|Sample|Pirate|Unl|Promo|Broadcast|Video|Save Data|Not for Resale)\\b[^()]*\\)")
private val REVISION = Regex("\\(Rev [^()]*\\)")

// Words that many titles and file names share, so they don't show that two are the same game
private val GENERIC_WORDS = setOf(
    "and", "for", "from", "the", "with", "you", "your",
    "best", "collection", "game", "games", "new", "pack", "part", "party", "series", "special", "super", "touch", "trainer", "training", "vol", "volume",
    "beta", "demo", "dsi", "edition", "hack", "nds", "nintendo", "patched", "rev", "rom", "trimmed", "version",
    "english", "eur", "europe", "japan", "japanese", "jpn", "usa", "world",
)

/** Finds the No-Intro entry of a ROM, whose name is also the name of its libretro art. */
class NoIntroIndex(games: List<DatGame>) {

    private val gamesByCode = games.filter { it.serial?.length == GAME_CODE_LENGTH }.groupBy { it.serial }
    private val gamesByCrc32 = games.filter { it.crc32 != null }.associateBy { it.crc32 }

    /** The entry with [gameCode] that [fileStem] names, or else one that [fileStem] or [bannerTitle] speaks for, as a patched ROM can carry another game's code. */
    fun findByGameCode(gameCode: String, fileStem: String, bannerTitle: String): DatGame? {
        // Also for a code that is empty or garbage, as a ROM's header can hold anything
        val candidates = gamesByCode[gameCode] ?: return null
        candidates.firstOrNull { it.name.equals(fileStem, ignoreCase = true) }?.let { return it }

        val region = regionOf(gameCode)
        return candidates
            .filter { isSameTitle(it.name, fileStem) || isSameTitle(it.name, bannerTitle) }
            .maxByOrNull { game ->
                val isOfRegion = region != null && (game.region?.contains(region) == true || region in game.name)
                releaseRank(game.name) * 2 + if (isOfRegion) 1 else 0
            }
    }

    fun findByCrc32(crc32: String): DatGame? = gamesByCrc32[crc32]
}

/** What GameTDB knows of a game, in the shape the library stores. */
data class LibretroDetails(
    val developer: String?,
    val publisher: String?,
    val genre: String?,
    val description: String?,
    val released: String?,
    val releasedGranularity: String?,
)

/** Finds a matched game's details by its game code, since the two DATs name games differently. */
class LibretroDetailsIndex(games: List<DatGame>) {

    private val gamesByCode = games.filter { it.serial?.length == GAME_CODE_LENGTH }.groupBy { it.serial }

    fun find(game: DatGame): LibretroDetails? {
        // Unrelated prototypes and demos share some codes
        val entries = gamesByCode[game.serial].orEmpty().filter { isSameTitle(it.name, game.name) }.sortedByDescending { releaseRank(it.name) }
        if (entries.isEmpty()) {
            return null
        }
        val dated = entries.firstOrNull { it.releaseYear != null }
        return LibretroDetails(
            developer = entries.firstNotNullOfOrNull { it.developer },
            publisher = entries.firstNotNullOfOrNull { it.publisher },
            genre = entries.firstNotNullOfOrNull { it.genre },
            description = entries.firstNotNullOfOrNull { it.description },
            released = dated?.releaseDate(),
            releasedGranularity = dated?.releaseGranularity(),
        )
    }
}

/** Whether two names share a word that says something, or are the same title made of words that don't. */
internal fun isSameTitle(first: String, second: String): Boolean {
    val firstWords = titleWords(first)
    val secondWords = titleWords(second)
    return firstWords.any { it in secondWords && isMeaningful(it) } || (firstWords.isNotEmpty() && firstWords == secondWords)
}

private fun titleWords(name: String): List<String> {
    val plain = Normalizer.normalize(name.replace(TAGS, " ").replace(APOSTROPHES, ""), Normalizer.Form.NFD).replace(MARKS, "")
    return plain.lowercase(Locale.ROOT).split(WORD_BREAKS).filter { it.isNotEmpty() }
}

private fun isMeaningful(word: String): Boolean {
    return word.length >= MIN_WORD_LENGTH && word.any { it.isLetter() } && word !in GENERIC_WORDS
}

/** The retail game first, then a revision, whose art is more often missing, then demos and the like. */
private fun releaseRank(name: String): Int = when {
    ODD_RELEASE.containsMatchIn(name) -> 0
    REVISION.containsMatchIn(name) -> 1
    else -> 2
}

/** The region that a game code's last letter stands for, as No-Intro names it. */
private fun regionOf(gameCode: String): String? = when (gameCode.last()) {
    'E', 'L', 'O' -> "USA"
    'P', 'V', 'W', 'X', 'Y', 'Z' -> "Europe"
    'J' -> "Japan"
    'K' -> "Korea"
    'C' -> "China"
    'U' -> "Australia"
    'D' -> "Germany"
    'F' -> "France"
    'I' -> "Italy"
    'S' -> "Spain"
    'H' -> "Netherlands"
    else -> null
}

private fun DatGame.releaseDate(): String = buildString {
    append(releaseYear)
    if (releaseMonth != null) {
        append("-%02d".format(Locale.ROOT, releaseMonth))
        if (releaseDay != null) append("-%02d".format(Locale.ROOT, releaseDay))
    }
}

private fun DatGame.releaseGranularity(): String = if (releaseMonth == null) "year" else if (releaseDay == null) "month" else "day"
