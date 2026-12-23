package me.magnum.melonds.impl.libretro

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LibretroMatchingTest {

    private val index = NoIntroIndex(
        listOf(
            DatGame("Personal Trainer - Walking (USA) (En,Fr,Es)", "USA", "IMWE", "11111111"),
            DatGame("Pokemon - Black Version 2 (USA, Europe) (NDSi Enhanced)", "USA, Europe", "IREO", "22222222"),
            DatGame("CycloDS Evolution (World) (Unl)", "World", "ASME", "33333333"),
            DatGame("Super Mario 64 DS (USA) (Demo) (Kiosk)", "USA", "ASME", "44444444"),
            DatGame("Super Mario 64 DS (USA, Australia) (Rev 1)", "USA, Australia", "ASME", "55555555"),
            DatGame("Super Mario 64 DS (USA)", "USA", "ASME", "66666666"),
            DatGame("Trauma Center (Europe)", "Europe", "AKDE", "77777777"),
            DatGame("Trauma Center - Under the Knife (USA)", "USA", "AKDE", "88888888"),
            DatGame("Up (USA) (En,Fr)", "USA", "BUPE", "99999999"),
        ),
    )

    private fun find(gameCode: String, fileStem: String, bannerTitle: String = "") = index.findByGameCode(gameCode, fileStem, bannerTitle)?.name

    @Test
    fun theExactNameWinsOverABetterRelease() {
        assertEquals("Super Mario 64 DS (USA, Australia) (Rev 1)", find("ASME", "super mario 64 ds (USA, Australia) (Rev 1)"))
    }

    @Test
    fun theExactNameWithAnotherGameCodeIsNoMatch() {
        assertNull(find("IMWE", "Super Mario 64 DS (USA)"))
    }

    @Test
    fun theRetailReleaseWinsOverRevisionsAndDemos() {
        assertEquals("Super Mario 64 DS (USA)", find("ASME", "0037 - Super Mario 64 DS (U)(Trashman)"))
    }

    @Test
    fun theGameCodesRegionDecidesBetweenRetailReleases() {
        assertEquals("Trauma Center - Under the Knife (USA)", find("AKDE", "trauma_center"))
    }

    @Test
    fun theBannerTitleSpeaksForARomWithAnyFileName() {
        assertEquals("Super Mario 64 DS (USA)", find("ASME", "game1", "SUPER MARIO 64 DS"))
    }

    @Test
    fun aPatchedRomWithAnotherGamesCodeIsNoMatch() {
        assertNull(find("IMWE", "Pokemon - Black Version 2 (USA_ Europe) (NDSi Enhanced) (patched)", "Pokémon Black Version 2"))
        assertNull(find("IMWE", "Pokemon trainer", "Pokemon Trainer Edition"))
    }

    @Test
    fun anyHeaderBytesAreSafeAsAGameCode() {
        listOf("", "\u0000\u0000\u0000\u0000", "AS\u0000\u0000", "\uFFFD\uFFFD", "ポケモン", "####", "ASMEE").forEach {
            assertNull(it, find(it, "Super Mario 64 DS (USA)", "Super Mario 64 DS"))
        }
    }

    @Test
    fun accentsCaseAndPunctuationDoNotMatter() {
        assertTrue(isSameTitle("Pokemon - Black Version 2 (USA)", "POKÉMON_black"))
        assertTrue(isSameTitle("Professor Layton's Game (USA)", "laytons"))
        assertTrue(isSameTitle("Taiko no Tatsujin DS (Japan)", "1235 - Taiko no Tatsujin DS (J)(Independent)"))
    }

    @Test
    fun sharedTagsNumbersAndCommonWordsSayNothing() {
        assertFalse(isSameTitle("Contra 4 (USA) (Konami)", "Zoo 4 (USA) (Konami)"))
        assertFalse(isSameTitle("The New Game 2008", "New Super 2008 Collection the"))
        assertFalse(isSameTitle("", ""))
    }

    @Test
    fun aTitleOfOnlyShortWordsHasToBeTheSame() {
        assertEquals("Up (USA) (En,Fr)", find("BUPE", "UP (E)"))
        assertNull(find("BUPE", "Up and away"))
    }

    @Test
    fun theCrcFindsTheGameWhateverItIsCalled() {
        assertEquals("Personal Trainer - Walking (USA) (En,Fr,Es)", index.findByCrc32("11111111")?.name)
        assertNull(index.findByCrc32("00000000"))
    }

    @Test
    fun detailsJoinOnTheGameCodeOfTheSameTitle() {
        val details = LibretroDetailsIndex(
            listOf(
                DatGame("Barbie in the 12 Dancing Princesses (USA)", serial = "ABCE", publisher = "Wrong"),
                DatGame("Trauma Center: Under the Knife (USA) (Rev 1)", serial = "ABCE", developer = "Rev developer", genre = "Simulation"),
                DatGame("Trauma Center: Under the Knife (USA)", serial = "ABCE", developer = "Atlus", releaseYear = 2005, releaseMonth = 10),
            ),
        )

        assertEquals(LibretroDetails("Atlus", null, "Simulation", null, "2005-10", "month"), details.find(DatGame("Trauma Center - Under the Knife (USA)", serial = "ABCE")))
        assertNull(details.find(DatGame("Crash Landed (USA) (Proto)", serial = "ABCE")))
        assertNull(details.find(DatGame("Trauma Center (USA)", serial = null)))
    }

    @Test
    fun aGameWithoutAUsableCodeIsNotFoundByOne() {
        val index = NoIntroIndex(listOf(DatGame("Game (USA)", serial = ""), DatGame("Game (USA)", serial = null)))

        assertNull(index.findByGameCode("", "Game (USA)", "Game"))
    }

    @Test
    fun theCrc32IsWrittenAsInTheDat() {
        assertEquals("CBF43926", crc32Of("123456789".byteInputStream()) {})
        assertEquals("00000000", crc32Of(ByteArray(0).inputStream()) {})
    }
}
