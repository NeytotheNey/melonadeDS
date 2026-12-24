package me.magnum.melonds.ui.common.crest

import java.text.Normalizer

private val SPACES = Regex("[\\s\\p{Z}]+")
// Not all marks, as kana and some scripts' vowels are written with others
private val ACCENTS = Regex("[\\u0300-\\u036F]+")
// Longer than any game's name; a ROM can carry whatever text it likes
private const val MAX_LENGTH = 200

/** All of [title] on one line without its accents, for the big letters at the side of the library's picture. */
fun sidewaysName(title: String): String {
    val plain = Normalizer.normalize(title.take(MAX_LENGTH), Normalizer.Form.NFD).replace(ACCENTS, "")
    // Half of a character at the cut would be drawn as a box
    return Normalizer.normalize(plain, Normalizer.Form.NFC).replace(SPACES, " ").trim().trimEnd { it.isHighSurrogate() }
}
