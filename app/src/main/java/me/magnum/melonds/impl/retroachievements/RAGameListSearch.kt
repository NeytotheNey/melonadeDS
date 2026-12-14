package me.magnum.melonds.impl.retroachievements

import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.rcheevosapi.model.RAGameListEntry
import java.text.Normalizer

private val MARKS = Regex("\\p{M}+")
private val NOT_LETTER_OR_DIGIT = Regex("[^\\p{L}\\p{N}]+")

/** Games whose title holds every word of [query], ignoring case, accents and punctuation; titles that start with it come first, each id once. */
fun searchGameList(games: List<RAGameListEntry>, query: String, limit: Int): List<RAGameListEntry> {
    val normalizedQuery = normalizeTitle(query)
    val words = normalizedQuery.split(' ').filter { it.isNotEmpty() }
    if (words.isEmpty()) {
        return emptyList()
    }

    // The list comes from RetroAchievements, and the results screen keys its rows by game id
    return games.asSequence()
        .distinctBy { it.gameId }
        .map { it to normalizeTitle(it.title) }
        .filter { (_, title) -> words.all { title.contains(it) } }
        .sortedWith(compareBy({ (_, title) -> !title.startsWith(normalizedQuery) }, { (_, title) -> title }, { (game, _) -> game.consoleId }))
        .take(limit)
        .map { it.first }
        .toList()
}

/** The games in [games] that a ROM of [system] can be. */
fun gamesOfSystem(games: List<RAGameListEntry>, system: RomSystem): List<RAGameListEntry> {
    val consoleIds = RAGameListCache.consoleIds(system)
    return games.filter { it.consoleId in consoleIds }
}

/** Lowercase, no accents, and words split by single spaces, so "Pokémon: Black" matches "pokemon black". */
fun normalizeTitle(title: String): String {
    val withoutMarks = MARKS.replace(Normalizer.normalize(title, Normalizer.Form.NFD), "")
    return NOT_LETTER_OR_DIGIT.replace(withoutMarks.lowercase(), " ").trim()
}
