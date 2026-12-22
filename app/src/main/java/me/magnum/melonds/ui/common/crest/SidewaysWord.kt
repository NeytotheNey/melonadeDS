package me.magnum.melonds.ui.common.crest

import java.text.Normalizer

private val WORD_BREAKS = Regex("[\\s\\p{Z}]+")
// Marks stay, as some scripts write their vowels with them
private val PUNCTUATION = Regex("[^\\p{L}\\p{M}\\p{N}]")

/** The longest word of [title] without its punctuation, the first of several; a title of only punctuation comes back trimmed. */
fun sidewaysWord(title: String): String {
    // Composed first, so an accent typed as its own character doesn't count as a letter
    return Normalizer.normalize(title, Normalizer.Form.NFC)
        .split(WORD_BREAKS)
        .map { it.replace(PUNCTUATION, "") }
        .maxBy { it.codePointCount(0, it.length) }
        .ifEmpty { title.trim().ifEmpty { title } }
}
