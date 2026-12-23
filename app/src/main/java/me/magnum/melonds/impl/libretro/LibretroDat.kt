package me.magnum.melonds.impl.libretro

import java.io.IOException
import java.io.InputStream

/** One `game ( ... )` block of a libretro DAT; which fields it has depends on the file and the game. */
data class DatGame(
    val name: String,
    val region: String? = null,
    val serial: String? = null,
    val crc32: String? = null,
    val developer: String? = null,
    val publisher: String? = null,
    val genre: String? = null,
    val description: String? = null,
    val releaseYear: Int? = null,
    val releaseMonth: Int? = null,
    val releaseDay: Int? = null,
)

/** Means that the file is not a whole DAT, so what it lacks says nothing. */
class MalformedDatException(message: String) : IOException(message)

private const val MAX_GAMES = 100_000
private const val MAX_VALUE_LENGTH = 1000
private const val HEADER_START = "clrmamepro ("
private const val GAME_START = "game ("
private const val ROM_START = "rom ("
private const val BLOCK_START = " ("
private const val BLOCK_END = ")"
private val ROM_CRC32 = Regex(" crc ([0-9A-Fa-f]{8})(?= |$)")

/** Reads the games of a clrmamepro DAT, calling [ensureActive] before each line so that a cancelled sync stops here. */
fun parseDat(input: InputStream, ensureActive: () -> Unit = {}): List<DatGame> {
    val games = ArrayList<DatGame>()
    var hasHeader = false
    // Null outside of a block
    var fields: HashMap<String, String>? = null
    var isGame = false
    var isNested = false

    input.bufferedReader().forEachLine { rawLine ->
        ensureActive()
        val line = rawLine.trim()
        val block = fields
        when {
            line.isEmpty() -> {}
            block == null -> {
                if (!line.endsWith(BLOCK_START) || (!hasHeader && line != HEADER_START)) throw MalformedDatException("Not a DAT")
                hasHeader = true
                isGame = line == GAME_START
                fields = HashMap()
            }
            line == GAME_START || line == HEADER_START -> throw MalformedDatException("A block starts inside another")
            line == BLOCK_END && isNested -> isNested = false
            line == BLOCK_END -> {
                if (isGame) block.toGame()?.let(games::add)
                if (games.size > MAX_GAMES) throw MalformedDatException("Too many games")
                fields = null
            }
            line.endsWith(BLOCK_START) -> isNested = true
            line.startsWith(ROM_START) -> ROM_CRC32.findAll(line).lastOrNull()?.let { block.putIfAbsent("crc", it.groupValues[1]) }
            else -> readField(line, isNested, block)
        }
    }

    if (!hasHeader || fields != null) throw MalformedDatException("The DAT is cut off")
    return games
}

private fun readField(line: String, isNested: Boolean, into: MutableMap<String, String>) {
    val key = line.substringBefore(' ')
    // A ROM's own name is a file name
    if (isNested && key != "crc") return
    val value = line.substringAfter(' ', "").trim()
    // From the first quote to the last, so quotes in a name stay in it
    val text = if (value.length >= 2 && value.startsWith('"') && value.endsWith('"')) value.substring(1, value.length - 1).replace("\\\"", "\"") else value
    if (text.isNotBlank() && text.length <= MAX_VALUE_LENGTH) {
        into.putIfAbsent(key, text.trim())
    }
}

private fun Map<String, String>.toGame(): DatGame? {
    return DatGame(
        name = get("name") ?: return null,
        region = get("region"),
        serial = get("serial"),
        crc32 = get("crc")?.uppercase(),
        developer = get("developer"),
        publisher = get("publisher"),
        genre = get("genre"),
        description = get("description"),
        releaseYear = get("releaseyear")?.toIntOrNull()?.takeIf { it in 1000..9999 },
        releaseMonth = get("releasemonth")?.toIntOrNull()?.takeIf { it in 1..12 },
        releaseDay = get("releaseday")?.toIntOrNull()?.takeIf { it in 1..31 },
    )
}
