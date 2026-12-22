package me.magnum.melonds.impl.cheats

import me.magnum.melonds.impl.cheats.GbaCheatFileParser.FileCheat
import me.magnum.melonds.impl.cheats.GbaCheatFileParser.Result
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.io.ByteArrayInputStream

class GbaCheatFileParserTest {

    private fun parse(text: String) = GbaCheatFileParser.parse(text.toByteArray())

    @Test
    fun mgbaFileDirectivesComeBeforeTheName() {
        val file = """
            !reset
            !disabled
            # Infinite Money
            02000000:FF
            !reset
            !disabled
            !PARv3
            # Two Lines
            12345678 9ABCDEF0
            0FEDCBA9 87654321
        """.trimIndent()

        assertEquals(
            Result.Cheats(
                listOf(
                    FileCheat("Infinite Money", "02000000:FF"),
                    FileCheat("Two Lines", "12345678 9ABCDEF0 0FEDCBA9 87654321"),
                ),
                skipped = 0,
            ),
            parse(file),
        )
    }

    @Test
    fun mgbaCheatWithABadCodeIsSkipped() {
        val file = "# Good\n82025840 0044\n# Bad\n1234\n# No code\n"
        assertEquals(Result.Cheats(listOf(FileCheat("Good", "82025840 0044")), skipped = 2), parse(file))
    }

    @Test
    fun mgbaLinesBeforeTheFirstNameAreOneUnnamedCheat() {
        val file = "02000000:01\n02000001:02\n# Named\n02000002:03\n"
        assertEquals(
            Result.Cheats(listOf(FileCheat(null, "02000000:01 02000001:02"), FileCheat("Named", "02000002:03")), skipped = 0),
            parse(file),
        )
    }

    @Test
    fun crlfAndByteOrderMarkAreRead() {
        val bytes = byteArrayOf(0xEF.toByte(), 0xBB.toByte(), 0xBF.toByte()) + "# A\r\n02000000:01\r\n".toByteArray()
        assertEquals(Result.Cheats(listOf(FileCheat("A", "02000000:01")), skipped = 0), GbaCheatFileParser.parse(bytes))
    }

    @Test
    fun bytesThatAreNotUtf8DoNotStopTheImport() {
        val bytes = "# Caf".toByteArray() + byteArrayOf(0xE9.toByte(), 0xFF.toByte()) + "\n02000000:01\n".toByteArray()
        val result = GbaCheatFileParser.parse(bytes) as Result.Cheats
        assertEquals("02000000:01", result.cheats.single().code)
    }

    @Test
    fun emptyFileHasNoCheats() {
        assertEquals(Result.Empty, parse(""))
        assertEquals(Result.Empty, parse("\n\r\n  \n!disabled\n"))
    }

    @Test
    fun libretroFileCodesSeparatedByPlus() {
        val file = """
            cheats = 3

            cheat0_desc = "Infinite Money"
            cheat0_code = "02000000:FF+02000001:FF"
            cheat0_enable = true

            cheat1_desc = 'Single \"quoted\"'
            cheat1_code = "12345678 9ABCDEF0"
            cheat1_enable = false

            cheat2_desc = "Bad"
            cheat2_code = "XYZ"
        """.trimIndent()

        assertEquals(
            Result.Cheats(
                listOf(
                    FileCheat("Infinite Money", "02000000:FF 02000001:FF"),
                    FileCheat("Single \"quoted\"", "12345678 9ABCDEF0"),
                ),
                skipped = 1,
            ),
            parse(file),
        )
    }

    @Test
    fun libretroIndexOutsideTheCountIsNotSupported() {
        assertEquals(Result.Unsupported, parse("cheats = 1\ncheat1_code = \"02000000:01\"\n"))
        assertEquals(Result.Unsupported, parse("cheats = 1\nsomething else\n"))
    }

    @Test
    fun libretroZeroCheatsIsEmpty() {
        assertEquals(Result.Empty, parse("cheats = 0\n"))
    }

    @Test
    fun ezFlashFileIsNotSupported() {
        assertEquals(Result.Unsupported, parse("[Infinite Money]\nON=1234,FF;\n[GameInfo]\nName=Test\n"))
    }

    @Test
    fun textThatIsNoCheatFileIsNotSupported() {
        assertEquals(Result.Unsupported, parse("hello world\n"))
    }

    @Test
    fun overTheBoundsStops() {
        assertEquals(Result.TooLarge, GbaCheatFileParser.parse(ByteArray(GbaCheatFileParser.MAX_FILE_BYTES + 1)))
        assertEquals(Result.TooLarge, parse("# A\n" + "0".repeat(GbaCheatFileParser.MAX_LINE_CHARS + 1)))
        assertEquals(Result.TooLarge, parse("# A\n02000000:01\n".repeat(GbaCheatFileParser.MAX_CHEATS + 1)))
        assertEquals(Result.TooLarge, parse("cheats = 1001\n"))
        assertEquals(Result.TooLarge, parse("cheats = 99999999999999999999\n"))
    }

    @Test
    fun readBoundedStopsAfterTheLimit() {
        val small = ByteArray(10) { it.toByte() }
        assertArrayEquals(small, GbaCheatFileParser.readBounded(ByteArrayInputStream(small)))
        assertNull(GbaCheatFileParser.readBounded(ByteArrayInputStream(ByteArray(GbaCheatFileParser.MAX_FILE_BYTES + 1))))
    }
}
