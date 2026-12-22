package me.magnum.melonds.impl.cheats

import java.io.ByteArrayOutputStream
import java.io.InputStream

/** Reads a GBA cheat file, mGBA's `.cheats` or libretro's `.cht`, with the rules of mGBA's `mCheatParseFile` and `mCheatParseLibretroFile`. */
object GbaCheatFileParser {
    const val MAX_FILE_BYTES = 1024 * 1024
    const val MAX_CHEATS = 1000
    const val MAX_LINE_CHARS = 8192

    /** [name] is null when the file gives none; [code] is in the form the cheat form stores. */
    data class FileCheat(val name: String?, val code: String)

    sealed interface Result {
        /** [skipped] counts the cheats whose code is not a GBA code that `GbaCheatCode.lines` reads. */
        data class Cheats(val cheats: List<FileCheat>, val skipped: Int) : Result
        data object Empty : Result
        data object Unsupported : Result
        data object TooLarge : Result
    }

    private class Block(var name: String?) {
        val code = StringBuilder()
    }

    private const val BYTE_ORDER_MARK = "\uFEFF"
    private val libretroCount = Regex("cheats\\s*=\\s*(\\d+)(\\s.*)?")
    private val libretroEntry = Regex("cheat(\\d+)_([^=]*)=\\s*(.*)")

    /** The bytes of [input], or null when it holds more than [MAX_FILE_BYTES]. */
    fun readBounded(input: InputStream): ByteArray? {
        val output = ByteArrayOutputStream()
        val chunk = ByteArray(16 * 1024)
        while (true) {
            val count = input.read(chunk)
            if (count < 0) {
                return output.toByteArray()
            }
            output.write(chunk, 0, count)
            if (output.size() > MAX_FILE_BYTES) {
                return null
            }
        }
    }

    fun parse(bytes: ByteArray): Result {
        if (bytes.size > MAX_FILE_BYTES) {
            return Result.TooLarge
        }
        // Bytes that are not UTF-8 become U+FFFD
        val text = String(bytes, Charsets.UTF_8).removePrefix(BYTE_ORDER_MARK)
        return parseMgbaFile(text)
    }

    // A cheat starts at a `#` line and ends at the next one; `!` lines only set the next cheat's options, which the import ignores.
    private fun parseMgbaFile(text: String): Result {
        val blocks = mutableListOf<Block>()
        for (line in text.lineSequence()) {
            if (line.length > MAX_LINE_CHARS) {
                return Result.TooLarge
            }
            val trimmed = line.trim()
            if (trimmed.isEmpty() || trimmed.startsWith('!')) {
                continue
            }
            if (trimmed.startsWith('#')) {
                if (blocks.size == MAX_CHEATS) {
                    return Result.TooLarge
                }
                blocks.add(Block(trimmed.substring(1).trim().ifEmpty { null }))
                continue
            }
            if (blocks.isEmpty()) {
                // mGBA decides the format at the first code line before any cheat name
                if (libretroCount.matches(line)) {
                    return parseLibretroFile(text)
                }
                if (line.startsWith('[')) {
                    return Result.Unsupported
                }
                blocks.add(Block(null))
            }
            blocks.last().code.append(line).append('\n')
        }

        if (blocks.isEmpty()) {
            return Result.Empty
        }
        val onlyUnnamed = blocks.singleOrNull()?.takeIf { it.name == null }
        if (onlyUnnamed != null && GbaCheatCode.lines(onlyUnnamed.code.toString()) == null) {
            // No cheat name and no code: not a cheat file
            return Result.Unsupported
        }
        return toResult(blocks)
    }

    private fun parseLibretroFile(text: String): Result {
        var blocks: List<Block>? = null
        for (line in text.lineSequence()) {
            if (line.length > MAX_LINE_CHARS) {
                return Result.TooLarge
            }
            if (line.isBlank()) {
                continue
            }
            val countMatch = libretroCount.matchEntire(line)
            if (countMatch != null) {
                if (blocks != null) {
                    return Result.Unsupported
                }
                val count = countMatch.groupValues[1].toIntOrNull()?.takeIf { it <= MAX_CHEATS } ?: return Result.TooLarge
                blocks = List(count) { Block(null) }
                continue
            }
            val entry = libretroEntry.matchEntire(line) ?: return Result.Unsupported
            val index = entry.groupValues[1].toIntOrNull() ?: return Result.Unsupported
            val block = blocks?.getOrNull(index) ?: return Result.Unsupported
            val key = entry.groupValues[2]
            val value = entry.groupValues[3]
            // Keys are compared by prefix, as mGBA does; `enable` and the others are ignored
            if (key.startsWith("desc")) {
                block.name = parseQuoted(value).trim().ifEmpty { null }
            } else if (key.startsWith("code")) {
                block.code.append(parseQuoted(value)).append('\n')
            }
        }

        if (blocks.isNullOrEmpty()) {
            return Result.Empty
        }
        return toResult(blocks)
    }

    // mGBA's parseQuotedString: the value starts with a quote and ends at the same quote, the line end or an unknown escape.
    private fun parseQuoted(value: String): String {
        val quote = value.firstOrNull()?.takeIf { it == '"' || it == '\'' } ?: return ""
        val parsed = StringBuilder()
        var escaped = false
        for (char in value.substring(1)) {
            if (escaped) {
                when (char) {
                    'n' -> parsed.append('\n')
                    'r' -> parsed.append('\r')
                    '\\', '\'', '"' -> parsed.append(char)
                    else -> return parsed.toString()
                }
                escaped = false
            } else if (char == quote) {
                break
            } else if (char == '\\') {
                escaped = true
            } else {
                parsed.append(char)
            }
        }
        return parsed.toString()
    }

    private fun toResult(blocks: List<Block>): Result {
        val cheats = mutableListOf<FileCheat>()
        var skipped = 0
        for (block in blocks) {
            val lines = GbaCheatCode.lines(block.code.toString())
            if (lines == null) {
                skipped++
            } else {
                cheats.add(FileCheat(block.name, lines.joinToString(" ")))
            }
        }
        return Result.Cheats(cheats, skipped)
    }
}
