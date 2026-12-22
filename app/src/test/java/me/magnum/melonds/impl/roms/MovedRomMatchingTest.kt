package me.magnum.melonds.impl.roms

import android.net.FakeUri
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomSystem
import me.magnum.melonds.domain.model.rom.config.RomConfig
import me.magnum.melonds.domain.model.rom.config.RuntimeConsoleType
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test
import java.util.Date
import kotlin.time.Duration.Companion.minutes

class MovedRomMatchingTest {

    private fun rom(path: String, hash: String = "abc", size: Long? = 100, system: RomSystem = RomSystem.DS) = Rom(
        name = "Game",
        developerName = "Dev",
        fileName = path.substringAfterLast('/'),
        uri = FakeUri(path),
        parentTreeUri = FakeUri(path.substringBeforeLast('/')),
        config = RomConfig(),
        isDsiWareTitle = false,
        retroAchievementsHash = hash,
        system = system,
        fileSize = size,
        fileLastModified = 200,
    )

    /** Each match as "old path > new path". */
    private fun match(old: List<Rom>, scanned: List<Rom>): Set<String> {
        return matchMovedRoms(old, scanned) { it.uri.toString().split('/') }.mapTo(HashSet()) { "${it.old.uri} > ${it.scanned.uri}" }
    }

    @Test
    fun theSameFilesUnderANewTreeMatch() {
        val old = listOf(rom("old/a.nds", hash = "a"), rom("old/b.gba", hash = "b", system = RomSystem.GBA))
        val scanned = listOf(rom("new/b.gba", hash = "b", system = RomSystem.GBA), rom("new/a.nds", hash = "a"))

        assertEquals(setOf("old/a.nds > new/a.nds", "old/b.gba > new/b.gba"), match(old, scanned))
    }

    @Test
    fun aRenamedFileDoesNotMatch() {
        assertEquals(emptySet<String>(), match(listOf(rom("old/a.nds")), listOf(rom("new/b.nds"))))
    }

    @Test
    fun aFileWithTheSameNameAndAnotherSizeContentOrSystemDoesNotMatch() {
        val old = listOf(rom("old/a.nds"))

        assertEquals(emptySet<String>(), match(old, listOf(rom("new/a.nds", size = 101))))
        assertEquals(emptySet<String>(), match(old, listOf(rom("new/a.nds", hash = "def"))))
        assertEquals(emptySet<String>(), match(old, listOf(rom("new/a.nds", system = RomSystem.GBA))))
    }

    @Test
    fun aGameMissingInTheNewFolderHasNoMatch() {
        val old = listOf(rom("old/a.nds", hash = "a"), rom("old/b.nds", hash = "b"))

        assertEquals(setOf("old/a.nds > new/a.nds"), match(old, listOf(rom("new/a.nds", hash = "a"))))
    }

    @Test
    fun differentGamesWithTheSameNameInSubfoldersKeepTheirOwn() {
        val old = listOf(rom("old/x/game.nds", hash = "x"), rom("old/y/game.nds", hash = "y"))
        val scanned = listOf(rom("new/y/game.nds", hash = "y"), rom("new/x/game.nds", hash = "x"))

        assertEquals(setOf("old/x/game.nds > new/x/game.nds", "old/y/game.nds > new/y/game.nds"), match(old, scanned))
    }

    @Test
    fun copiesOfOneGameMatchByTheirSubfolder() {
        val old = listOf(rom("old/x/game.nds"), rom("old/y/game.nds"))
        val scanned = listOf(rom("new/y/game.nds"), rom("new/x/game.nds"))

        assertEquals(setOf("old/x/game.nds > new/x/game.nds", "old/y/game.nds > new/y/game.nds"), match(old, scanned))
    }

    @Test
    fun anEntryIsTakenByOneFileOnly() {
        assertEquals(setOf("old/x/game.nds > new/x/game.nds"), match(listOf(rom("old/x/game.nds")), listOf(rom("new/y/game.nds"), rom("new/x/game.nds"))))
        assertEquals(1, match(listOf(rom("old/game.nds")), listOf(rom("new/x/game.nds"), rom("new/y/game.nds"))).size)
        assertEquals(1, match(listOf(rom("old/x/game.nds"), rom("old/y/game.nds")), listOf(rom("new/game.nds"))).size)
    }

    @Test
    fun ofTwoEntriesForOneFileTheOneWithUserDataIsKept() {
        val unused = rom("old/x/game.nds")
        val played = rom("old/y/game.nds").copy(lastPlayed = Date(1_000))
        val configured = rom("old/z/game.nds").copy(config = RomConfig(runtimeConsoleType = RuntimeConsoleType.DSi))

        assertEquals(setOf("old/y/game.nds > new/x/game.nds"), match(listOf(unused, played), listOf(rom("new/x/game.nds"))))
        assertEquals(setOf("old/z/game.nds > new/x/game.nds"), match(listOf(unused, configured), listOf(rom("new/x/game.nds"))))
    }

    @Test
    fun theDefaultConfigOfADsiWareTitleIsNoUserData() {
        val unused = rom("old/x/game.nds").copy(isDsiWareTitle = true, config = RomConfig.forDsiWareTitle())
        val played = rom("old/y/game.nds").copy(isDsiWareTitle = true, config = RomConfig.forDsiWareTitle(), lastPlayed = Date(1_000))

        assertEquals(setOf("old/y/game.nds > new/x/game.nds"), match(listOf(unused, played), listOf(rom("new/x/game.nds"))))
    }

    @Test
    fun withoutAHashAnotherSizeOrSystemDoesNotMatch() {
        val old = listOf(rom("old/a.zip", hash = "", system = RomSystem.GBA))

        assertEquals(1, match(old, listOf(rom("new/a.zip", hash = "", system = RomSystem.GBA))).size)
        assertEquals(0, match(old, listOf(rom("new/a.zip", hash = "", size = 101, system = RomSystem.GBA))).size)
        assertEquals(0, match(old, listOf(rom("new/a.zip", hash = "", system = RomSystem.DS))).size)
    }

    @Test
    fun anUnknownSizeNeedsAHashAndABlankHashNeedsASize() {
        // An entry saved before the scan kept sizes, and a GBA file too large to be hashed
        assertEquals(1, match(listOf(rom("old/a.nds", size = null)), listOf(rom("new/a.nds"))).size)
        assertEquals(1, match(listOf(rom("old/a.gba", hash = "")), listOf(rom("new/a.gba", hash = ""))).size)
        assertEquals(0, match(listOf(rom("old/a.gba", hash = "", size = 0)), listOf(rom("new/a.gba", hash = "", size = 0))).size)
    }

    @Test
    fun theUserDataMovesToTheScannedFile() {
        val old = rom("old/a.nds").copy(config = RomConfig(runtimeConsoleType = RuntimeConsoleType.DSi), lastPlayed = Date(1_000), totalPlayTime = 5.minutes)
        val scanned = rom("new/b.nds").copy(name = "New name", fileLastModified = 300)

        val carried = carryOverUserData(old, scanned)

        assertSame(scanned.uri, carried.uri)
        assertSame(scanned.parentTreeUri, carried.parentTreeUri)
        assertEquals("New name", carried.name)
        assertEquals("b.nds", carried.fileName)
        assertEquals(300L, carried.fileLastModified)
        assertEquals(old.config, carried.config)
        assertEquals(old.lastPlayed, carried.lastPlayed)
        assertEquals(old.totalPlayTime, carried.totalPlayTime)
    }

    /** The library game that a shortcut to [shortcut] starts; each file is "tree|path in the tree", and the storage is "primary:". */
    private fun findByShortcut(shortcut: String, vararg library: String): String? {
        fun path(file: String): RomFilePath {
            val treeId = "primary:" + file.substringBefore('|')
            return RomFilePath(treeId + (if (treeId.endsWith(':')) "" else "/") + file.substringAfter('|'), treeId)
        }
        val roms = library.map { rom(it.replace('|', '/')).copy(uri = FakeUri(it)) }
        return findRomByFilePath(roms, path(shortcut)) { path(it.uri.toString()) }?.uri?.toString()
    }

    @Test
    fun aShortcutFindsTheOnlyGameWithItsFileName() {
        assertEquals("New|DS/a.nds", findByShortcut("Old|a.nds", "New|DS/b.nds", "New|DS/a.nds"))
        assertEquals("|a.nds", findByShortcut("Old|a.nds", "|a.nds"))
    }

    @Test
    fun aShortcutToAGameThatIsNotInTheLibraryFindsNone() {
        assertNull(findByShortcut("Old|x/a.nds", "New|x/b.nds"))
        assertNull(findByShortcut("Old|a.nds"))
    }

    @Test
    fun ofGamesWithOneNameAShortcutFindsTheOneInItsSubfolder() {
        assertEquals("New|y/a.nds", findByShortcut("Old|y/a.nds", "New|x/a.nds", "New|y/a.nds", "New|a.nds"))
    }

    @Test
    fun aShortcutFindsItsGameWhenTheNewFolderIsAParentOfTheOldOne() {
        // The other game has the old place in the chosen folder, but the shared path is longer for the right one
        assertEquals("Games|DS/a.nds", findByShortcut("Games/DS|a.nds", "Games|a.nds", "Games|DS/a.nds"))
    }

    @Test
    fun aShortcutToAGameAtTheTopOfTheFolderDoesNotFindOneInASubfolder() {
        assertEquals("New|a.nds", findByShortcut("Old|a.nds", "New|x/a.nds", "New|a.nds"))
    }

    @Test
    fun aPathWithoutAFileNameFindsNone() {
        assertNull(findRomByFilePath(listOf(rom("New/")), RomFilePath("primary:", null)) { RomFilePath("primary:New/", "primary:New") })
    }

    @Test
    fun aPathOutsideAnyTreeDoesNotWinATie() {
        val inTree = rom("New/a.nds")
        val outsideTree = rom("Other/a.nds")

        assertNull(findRomByFilePath(listOf(inTree, outsideTree), RomFilePath("primary:Old/a.nds", null)) {
            if (it === inTree) RomFilePath("primary:New/a.nds", "primary:New") else RomFilePath("primary:Other/a.nds", null)
        })
    }

    @Test
    fun aShortcutFindsNoneWhenSeveralGamesFitEquallyWell() {
        assertNull(findByShortcut("Old|z/a.nds", "New|x/a.nds", "New|y/a.nds"))
        assertNull(findByShortcut("Old|a.nds", "New|x/a.nds", "New|y/a.nds"))
    }
}
