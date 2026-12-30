package me.magnum.melonds.ui.romlist

import me.magnum.melonds.domain.model.SortingOrder
import java.util.Locale

private const val NO_LETTER = '#'

/** The letter from A to Z that [title] starts with, accents aside, or '#' for anything else. */
fun titleLetter(title: String): Char {
    val first = title.firstOrNull() ?: return NO_LETTER
    // ASCII has no accents to remove, which takes long for a whole library
    val letter = (if (first.code < 128) first else normalizeForSearch(first.toString()).firstOrNull())?.uppercaseChar()
    return if (letter != null && letter in 'A'..'Z') letter else NO_LETTER
}

/** The letters that games with [titles] have, in the order of the games. */
fun titleLetters(titles: List<String>, order: SortingOrder): List<Char> {
    // '#' comes before the letters here too
    val letters = titles.map(::titleLetter).distinct().sorted()
    return if (order == SortingOrder.ASCENDING) letters else letters.reversed()
}

/** A game's place in the alphabetical order: by its [title]'s letter, then the title without case and accents, then its own [id]. */
class TitlePlace(title: String, private val id: String) : Comparable<TitlePlace> {
    private val letter = titleLetter(title)
    private val plainTitle = normalizeForSearch(title).lowercase(Locale.ROOT)

    override fun compareTo(other: TitlePlace): Int = compareValuesBy(this, other, { it.letter }, { it.plainTitle }, { it.id })
}

/** The games in the alphabetical [order]. */
fun <T> List<Pair<T, TitlePlace>>.sortedByTitle(order: SortingOrder): List<T> {
    return (if (order == SortingOrder.ASCENDING) sortedBy { it.second } else sortedByDescending { it.second }).map { it.first }
}
