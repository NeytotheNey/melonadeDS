package me.magnum.melonds.impl.libretro

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Test
import java.util.concurrent.CancellationException

class LibretroDatTest {

    private val header = """
        clrmamepro (
        	name "Nintendo - Nintendo DS"
        	version 2026.01.01
        )

    """.trimIndent()

    private fun parse(games: String, ensureActive: () -> Unit = {}) = parseDat((header + games.trimIndent()).byteInputStream(), ensureActive)

    @Test
    fun aNoIntroGameHasItsCodeAndCrc() {
        val games = parse(
            """
            game (
            	name "Contra 4 (USA)"
            	region "USA"
            	serial "YCTE"
            	rom ( name "Contra 4 (USA).nds" size 67108864 crc 5af1b2c3 md5 0123456789ABCDEF0123456789ABCDEF sha1 0123456789ABCDEF0123456789ABCDEF01234567 serial "YCTE" )
            )
            """,
        )

        assertEquals(listOf(DatGame("Contra 4 (USA)", region = "USA", serial = "YCTE", crc32 = "5AF1B2C3")), games)
    }

    @Test
    fun aGameTdbGameHasItsDetailsAndKeepsItsOwnName() {
        val game = parse(
            """
            game (
            	name "Pokémon: Black (USA)"
            	serial "IRBE"
            	developer "Game Freak"
            	publisher "Nintendo"
            	releaseyear 2011
            	releasemonth 3
            	releaseday 6
            	genre "Role-Playing"
            	description "Begin your adventure..."
            	rom (
            		name "Other name.nds"
            		serial "XXXX"
            	)
            )
            """,
        ).single()

        assertEquals(
            DatGame("Pokémon: Black (USA)", null, "IRBE", null, "Game Freak", "Nintendo", "Role-Playing", "Begin your adventure...", 2011, 3, 6),
            game,
        )
    }

    @Test
    fun quotesInANameStayInIt() {
        val games = parse(
            """
            game (
            	name "The "Best" Game ) (USA)"
            	serial "AAAE"
            )
            game (
            	name "The \"Best\" Game 2 (USA)"
            )
            """,
        )

        assertEquals(listOf("The \"Best\" Game ) (USA)", "The \"Best\" Game 2 (USA)"), games.map { it.name })
    }

    @Test
    fun impossibleDatesAndMissingFieldsAreLeftOut() {
        val game = parse("game (\n\tname \"A\"\n\treleaseyear 0\n\treleasemonth 13\n\tserial \"\"\n)").single()

        assertEquals(DatGame("A"), game)
        assertNull(game.releaseYear)
    }

    @Test
    fun aFileCutOffAnywhereInAGameIsNotADat() {
        val whole = header + "game (\n\tname \"A\"\n\trom (\n\t\tname \"A.nds\"\n\t)\n)"
        val gameStart = header.length

        assertEquals(1, parseDat(whole.byteInputStream()).size)
        for (length in gameStart + 1 until whole.length) {
            assertThrows("cut at $length", MalformedDatException::class.java) { parseDat(whole.take(length).byteInputStream()) }
        }
    }

    @Test
    fun anythingElseIsNotADat() {
        listOf("", "<html>Blocked</html>", "404: Not Found", "game (\n\tname \"A\"\n)").forEach {
            assertThrows(it, MalformedDatException::class.java) { parseDat(it.byteInputStream()) }
        }
    }

    @Test
    fun parsingStopsWhenItIsCancelled() {
        var lines = 0

        assertThrows(CancellationException::class.java) {
            parse("game (\n\tname \"A\"\n)\n".repeat(1000)) { if (++lines > 10) throw CancellationException() }
        }
        assertEquals(11, lines)
    }
}
