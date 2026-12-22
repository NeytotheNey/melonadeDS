package me.magnum.melonds.ui.common.crest

import me.magnum.melonds.domain.model.rom.Rom
import kotlin.math.hypot

/** The corner a crest cell's triangle leaves out. */
enum class CrestCorner {
    TOP_LEFT,
    TOP_RIGHT,
    BOTTOM_RIGHT,
    BOTTOM_LEFT;

    fun mirrored(): CrestCorner = when (this) {
        TOP_LEFT -> TOP_RIGHT
        TOP_RIGHT -> TOP_LEFT
        BOTTOM_RIGHT -> BOTTOM_LEFT
        BOTTOM_LEFT -> BOTTOM_RIGHT
    }
}

/** One filled cell: a square, or a triangle without its [cutCorner]. */
data class CrestCell(val column: Int, val row: Int, val cutCorner: CrestCorner?)

/** The mirrored pattern that stands for a game, in a strong and a faint layer. */
data class CrestPattern(val strong: List<CrestCell>, val faint: List<CrestCell>) {
    companion object {
        const val SIZE = 14
        private const val HALF = SIZE / 2
        private const val STRONG_SHARE = 0.72

        /** The same [seed] always gives the same pattern. */
        fun of(seed: String): CrestPattern {
            val random = CrestRandom(seed)
            val strong = mutableListOf<CrestCell>()
            val faint = mutableListOf<CrestCell>()
            for (row in 0 until SIZE) {
                for (column in 0 until HALF) {
                    val distance = hypot((HALF - 0.5 - column) / HALF, (row - (HALF - 0.5)) / HALF)
                    // Each cell draws its three numbers even when it stays empty, or the cells after it would change
                    val fill = random.next()
                    val corner = CrestCorner.entries[(random.next() * CrestCorner.entries.size).toInt()]
                    val layer = if (random.next() < STRONG_SHARE) strong else faint
                    if (distance > 1.05 || fill > 1.02 - distance * 0.45) continue

                    val cutCorner = if (fill < 0.5 - distance * 0.2) null else corner
                    layer += CrestCell(column, row, cutCorner)
                    layer += CrestCell(SIZE - 1 - column, row, cutCorner?.mirrored())
                }
            }
            return CrestPattern(strong, faint)
        }
    }
}

/** What a [rom]'s crest and its fallback tint are made from: the hash of its content, else its file name, else its name. */
fun crestSeed(rom: Rom): String = rom.retroAchievementsHash.ifBlank { rom.fileName.ifBlank { rom.name } }

/** The mockup's generator: an FNV-1a hash of the seed, then mulberry32. */
private class CrestRandom(seed: String) {
    private var state = FNV_OFFSET

    init {
        var index = 0
        while (index < seed.length) {
            // The mockup's loop takes only the first half of a surrogate pair
            state = (state xor seed[index].code) * FNV_PRIME
            index += Character.charCount(seed.codePointAt(index))
        }
    }

    /** From 0 up to, but not including, 1. */
    fun next(): Double {
        state += 0x6D2B79F5
        var mixed = (state xor (state ushr 15)) * (state or 1)
        mixed = (mixed + (mixed xor (mixed ushr 7)) * (mixed or 61)) xor mixed
        return (mixed xor (mixed ushr 14)).toUInt().toDouble() / 4294967296.0
    }

    private companion object {
        const val FNV_OFFSET = 0x811C9DC5.toInt()
        const val FNV_PRIME = 16777619
    }
}
