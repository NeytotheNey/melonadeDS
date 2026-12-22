package me.magnum.melonds.impl.cheats

/** A GBA cheat code as the user typed it, read as the lines mGBA takes. */
object GbaCheatCode {
    const val MAX_LINES = 256

    private val separators = Regex("[\\s+]+")
    private val hex8 = Regex("[0-9A-F]{8}")
    private val hex4 = Regex("[0-9A-F]{4}")
    // Address:value, one, two or four bytes
    private val raw = Regex("[0-9A-F]{8}:(?:[0-9A-F]{2}|[0-9A-F]{4}|[0-9A-F]{8})")

    /** The mGBA lines of [code], whose parts whitespace or `+` separate: `XXXXXXXX:YY` (or 4 or 8 value digits), `XXXXXXXX YYYYYYYY` or `XXXXXXXX YYYY`; null when a part is none of them. */
    fun lines(code: String): List<String>? {
        val tokens = code.uppercase().split(separators).filter { it.isNotEmpty() }
        val lines = mutableListOf<String>()
        var index = 0
        while (index < tokens.size) {
            val token = tokens[index]
            val next = tokens.getOrNull(index + 1)
            if (raw.matches(token)) {
                lines.add(token)
                index++
            } else if (hex8.matches(token) && next != null && (hex8.matches(next) || hex4.matches(next))) {
                lines.add("$token $next")
                index += 2
            } else {
                return null
            }
            if (lines.size > MAX_LINES) {
                return null
            }
        }
        return lines.takeIf { it.isNotEmpty() }
    }
}
