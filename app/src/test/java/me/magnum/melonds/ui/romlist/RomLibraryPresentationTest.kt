package me.magnum.melonds.ui.romlist

import me.magnum.melonds.domain.model.RomListViewMode
import me.magnum.melonds.domain.model.SortingMode
import me.magnum.melonds.domain.model.SortingOrder
import me.magnum.melonds.domain.model.rom.RomLibraryMetadata
import me.magnum.melonds.domain.model.rom.RomSystem
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RomLibraryPresentationTest {

    private data class Game(val name: String, val played: Boolean = false, val achievements: Boolean = false)

    private val played = Game("played", played = true)
    private val untouched = Game("untouched")
    private val withAchievements = Game("achievements", played = true, achievements = true)
    private val games = listOf(played, untouched, withAchievements)

    private fun filter(filter: RomLibraryFilter) = filterLibrary(games, filter, { it.played }, { it.achievements })

    @Test
    fun allKeepsEverythingInOrder() {
        assertEquals(games, filter(RomLibraryFilter.ALL))
    }

    @Test
    fun playedAndNotPlayedSplitTheLibrary() {
        assertEquals(listOf(played, withAchievements), filter(RomLibraryFilter.PLAYED))
        assertEquals(listOf(untouched), filter(RomLibraryFilter.NOT_PLAYED))
    }

    @Test
    fun hasAchievementsGoesByAchievementsOnly() {
        assertEquals(listOf(withAchievements), filter(RomLibraryFilter.HAS_ACHIEVEMENTS))
    }

    @Test
    fun anEmptyLibraryIsSaidToBeEmptyWhateverTheFilter() {
        RomLibraryFilter.entries.forEach {
            assertEquals(LibraryEmptyReason.NO_ROMS, libraryEmptyReason(LibraryTab.ALL, false, it, isSearching = false))
        }
    }

    @Test
    fun aSearchWithNoMatchesIsBlamedOnTheSearch() {
        assertEquals(LibraryEmptyReason.NO_SEARCH_RESULTS, libraryEmptyReason(LibraryTab.ALL, false, RomLibraryFilter.ALL, isSearching = true))
        assertEquals(LibraryEmptyReason.NO_SEARCH_RESULTS, libraryEmptyReason(LibraryTab.ALL, false, RomLibraryFilter.PLAYED, isSearching = true))
    }

    @Test
    fun aSearchThatTheFilterEmptiesIsBlamedOnBoth() {
        assertEquals(LibraryEmptyReason.NO_SEARCH_AND_FILTER_RESULTS, libraryEmptyReason(LibraryTab.ALL, true, RomLibraryFilter.PLAYED, isSearching = true))
    }

    @Test
    fun aFilterAloneGetsItsOwnMessage() {
        assertEquals(LibraryEmptyReason.NOTHING_PLAYED, libraryEmptyReason(LibraryTab.ALL, true, RomLibraryFilter.PLAYED, isSearching = false))
        assertEquals(LibraryEmptyReason.EVERYTHING_PLAYED, libraryEmptyReason(LibraryTab.ALL, true, RomLibraryFilter.NOT_PLAYED, isSearching = false))
        assertEquals(LibraryEmptyReason.NO_ACHIEVEMENTS, libraryEmptyReason(LibraryTab.ALL, true, RomLibraryFilter.HAS_ACHIEVEMENTS, isSearching = false))
    }

    @Test
    fun showAllIsOfferedForAFilterThatHidesGamesOnceNoRefreshRuns() {
        assertEquals(true, offersShowAll(RomLibraryFilter.PLAYED, hasRomsBeforeFilter = true, isRefreshing = false))
        assertEquals(false, offersShowAll(RomLibraryFilter.PLAYED, hasRomsBeforeFilter = true, isRefreshing = true))
        assertEquals(false, offersShowAll(RomLibraryFilter.ALL, hasRomsBeforeFilter = true, isRefreshing = false))
        assertEquals(false, offersShowAll(RomLibraryFilter.PLAYED, hasRomsBeforeFilter = false, isRefreshing = false))
    }

    @Test
    fun theFocusWaitsForGamesWhileARefreshShowsNone() {
        assertNull(gamesForFocus(emptyList<String>(), isRefreshing = true))
        assertNull(gamesForFocus<String>(null, isRefreshing = false))
        assertEquals(emptyList<String>(), gamesForFocus(emptyList<String>(), isRefreshing = false))
        assertEquals(listOf("a"), gamesForFocus(listOf("a"), isRefreshing = true))
    }

    @Test
    fun theHeaderNamesTheAlphabeticOrder() {
        assertEquals(LibraryOrderLabel.A_TO_Z, libraryOrderLabel(SortingMode.ALPHABETICALLY, SortingOrder.ASCENDING))
        assertEquals(LibraryOrderLabel.Z_TO_A, libraryOrderLabel(SortingMode.ALPHABETICALLY, SortingOrder.DESCENDING))
    }

    @Test
    fun theHeaderNamesTheOrderEvenWhenNothingWasPlayed() {
        assertEquals(LibraryOrderLabel.RECENTLY_PLAYED, libraryOrderLabel(SortingMode.RECENTLY_PLAYED, SortingOrder.DESCENDING))
        assertEquals(LibraryOrderLabel.LEAST_RECENTLY_PLAYED, libraryOrderLabel(SortingMode.RECENTLY_PLAYED, SortingOrder.ASCENDING))
    }

    @Test
    fun aTabWithoutGamesNamesItsSystemUnlessASearchIsWhy() {
        assertEquals(LibraryEmptyReason.NO_DS_GAMES, libraryEmptyReason(LibraryTab.DS, false, RomLibraryFilter.PLAYED, isSearching = false))
        assertEquals(LibraryEmptyReason.NO_GBA_GAMES, libraryEmptyReason(LibraryTab.GBA, false, RomLibraryFilter.ALL, isSearching = false))
        assertEquals(LibraryEmptyReason.NO_SEARCH_RESULTS, libraryEmptyReason(LibraryTab.GBA, false, RomLibraryFilter.ALL, isSearching = true))
        assertEquals(LibraryEmptyReason.NOTHING_PLAYED, libraryEmptyReason(LibraryTab.GBA, true, RomLibraryFilter.PLAYED, isSearching = false))
    }

    @Test
    fun theTabsWrapAroundAndHoldTheirSystemsGames() {
        assertEquals(LibraryTab.DS, LibraryTab.ALL.step(1))
        assertEquals(LibraryTab.ALL, LibraryTab.GBA.step(1))
        assertEquals(LibraryTab.GBA, LibraryTab.ALL.step(-1))
        assertEquals(listOf(LibraryTab.ALL, LibraryTab.DS), LibraryTab.entries.filter { it.includes(RomSystem.DS) })
        assertEquals(listOf(LibraryTab.ALL, LibraryTab.GBA), LibraryTab.entries.filter { it.includes(RomSystem.GBA) })
    }

    @Test
    fun theStoredViewsOpenAsTheyAreAndAMosaicAsTheLargePicture() {
        // The names are what is stored
        val shown = RomListViewMode.entries.associate { it.name.lowercase() to it.shown() }
        assertEquals(
            mapOf("list" to RomListViewMode.LIST, "tiles" to RomListViewMode.TILES, "grid" to RomListViewMode.GRID, "mosaic" to RomListViewMode.GRID),
            shown,
        )
    }

    @Test
    fun theViewButtonGoesThroughAllThreeViews() {
        assertEquals(RomListViewMode.TILES, RomListViewMode.LIST.next())
        assertEquals(RomListViewMode.GRID, RomListViewMode.TILES.next())
        assertEquals(RomListViewMode.LIST, RomListViewMode.GRID.next())
    }

    @Test
    fun aGameWithoutAnIconGetsTheFirstLettersOfItsTitle() {
        assertEquals("CC", titleInitials("Comet Courier"))
        assertEquals("St", titleInitials("Starfall"))
        assertEquals("Lt", titleInitials("  Leaf & the Tide"))
        assertEquals("7", titleInitials("7"))
        assertEquals("\uD842\uDFB7\u5CF6", titleInitials("\uD842\uDFB7\u5CF6\u7269\u8A9E"))
        assertEquals("!", titleInitials(" !? "))
        assertEquals("", titleInitials(""))
    }

    private fun style(
        customName: String? = null,
        name: String = "demo_final",
        fileName: String = "demo_final.nds",
        metadata: RomLibraryMetadata = RomLibraryMetadata(),
        hasArt: Boolean = false,
    ) = romTileStyle(customName, name, fileName, metadata, hasArt)

    @Test
    fun artWinsWhateverElseIsMissing() {
        assertEquals(RomTileStyle.ART, style(hasArt = true))
    }

    @Test
    fun aNameMadeUpFromTheFileIsNoMetadata() {
        assertEquals(RomTileStyle.NO_METADATA, style())
        assertEquals(RomTileStyle.NO_METADATA, style(name = ""))
    }

    @Test
    fun aBannerTitleLooksIntentional() {
        assertEquals(RomTileStyle.TITLED, style(name = "Comet Courier"))
    }

    @Test
    fun aPublisherOrRetroAchievementsTitleOrCustomNameIsEnoughToCountAsKnown() {
        assertEquals(RomTileStyle.TITLED, style(metadata = RomLibraryMetadata(publisher = "Starlane")))
        assertEquals(RomTileStyle.TITLED, style(metadata = RomLibraryMetadata(title = "Comet Courier")))
        assertEquals(RomTileStyle.TITLED, style(customName = "My game"))
    }

    @Test
    fun theFileStemLosesOnlyTheExtension() {
        assertEquals("Comet_Courier_(EU)", romFileStem("Comet_Courier_(EU).nds"))
        assertEquals("v1.1.demo", romFileStem("v1.1.demo.zip"))
        assertEquals("no extension", romFileStem("no extension"))
    }

    @Test
    fun displayTitlesPreferTheUserThenTheBannerThenRetroAchievementsThenTheFile() {
        val withRaTitle = RomLibraryMetadata(title = "RA Title")
        val noRaTitle = RomLibraryMetadata()

        assertEquals("Mine", withRaTitle.displayTitle("Mine", "Banner", "game.nds"))
        assertEquals("Banner", withRaTitle.displayTitle(null, "Banner", "game.nds"))
        assertEquals("RA Title", withRaTitle.displayTitle(null, "game", "game.nds"))
        assertEquals("RA Title", withRaTitle.displayTitle(null, " ", "game.nds"))
        assertEquals("game", noRaTitle.displayTitle(null, "game", "game.nds"))
        assertEquals("game", noRaTitle.displayTitle(null, "", "game.nds"))
    }

    @Test
    fun anIconOfOneColorIsBlank() {
        assertEquals(true, isBlankIcon(IntArray(1024)))
        assertEquals(true, isBlankIcon(IntArray(1024) { 0x7F123456 }))
        assertEquals(false, isBlankIcon(IntArray(1024) { if (it == 500) 1 else 0 }))
    }

    @Test
    fun theAppNameSplitsAroundTheAccent() {
        assertEquals(AppNameParts("melonade", "DS", ""), splitAppName("melonadeDS"))
        assertEquals(AppNameParts("melonade", "DS", " Dev"), splitAppName("melonadeDS Dev"))
        assertEquals(AppNameParts("melonade", "DS", " Nightly"), splitAppName("melonadeDS Nightly"))
        assertEquals(AppNameParts("Other", "", ""), splitAppName("Other"))
    }
}
