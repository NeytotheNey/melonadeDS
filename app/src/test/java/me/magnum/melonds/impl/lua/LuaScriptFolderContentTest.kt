package me.magnum.melonds.impl.lua

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import me.magnum.melonds.domain.model.emulator.LuaScriptModule
import me.magnum.melonds.impl.lua.LuaScriptFolderContent.Child
import me.magnum.melonds.impl.lua.LuaScriptFolderContent.FoundFile
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Collections
import kotlin.random.Random

class LuaScriptFolderContentTest {

    /** A folder tree for [LuaScriptFolderContent.walk], mapping each folder path ("" is the root) to its children's names. */
    private class FakeTree(private val folders: Map<String, List<String>>, private val unreadable: Set<String> = emptySet()) {
        val listed: MutableList<String> = Collections.synchronizedList(mutableListOf())

        fun list(path: String): List<Child<String>>? {
            listed.add(path)
            if (path in unreadable) {
                return null
            }
            return folders[path]?.map { name ->
                val isFolder = name.endsWith("/")
                val childName = name.removeSuffix("/")
                Child(childName, isFolder, size = 10L, handle = if (path.isEmpty()) childName else "$path/$childName")
            }
        }
    }

    private fun walk(tree: FakeTree, scriptPaths: Set<String> = emptySet()) = runBlocking { LuaScriptFolderContent.walk("", tree::list, scriptPaths) }!!

    private fun listScripts(tree: FakeTree, files: FakeFiles) = runBlocking { LuaScriptFolderContent.listScripts("", tree::list, files::readStart) }

    @Test
    fun moduleNamesComeFromThePath() {
        assertEquals("lib.util", LuaScriptFolderContent.getModuleName("lib/util.lua"))
        assertEquals("lib", LuaScriptFolderContent.getModuleName("lib/init.lua"))
        assertEquals("a.b.c", LuaScriptFolderContent.getModuleName("a/b/c.LUA"))
        assertEquals("a.b", LuaScriptFolderContent.getModuleName("a/b/init.lua"))
        assertEquals("my-lib.x_2", LuaScriptFolderContent.getModuleName("my-lib/x_2.lua"))
    }

    @Test
    fun topLevelFilesAndOddNamesAreNotModules() {
        assertNull(LuaScriptFolderContent.getModuleName("util.lua"))
        assertNull(LuaScriptFolderContent.getModuleName("lib/my util.lua"))
        assertNull(LuaScriptFolderContent.getModuleName("my lib/util.lua"))
        assertNull(LuaScriptFolderContent.getModuleName("lib/util.v2.lua"))
        assertNull(LuaScriptFolderContent.getModuleName("lib/.lua"))
        assertNull(LuaScriptFolderContent.getModuleName("lib/util.txt"))
        assertNull(LuaScriptFolderContent.getModuleName("lib/ütil.lua"))
    }

    @Test
    fun imagePaths() {
        assertTrue(LuaScriptFolderContent.isImagePath("hud.png"))
        assertTrue(LuaScriptFolderContent.isImagePath("img/hud.PNG"))
        assertFalse(LuaScriptFolderContent.isImagePath("img/hud icon.png"))
        assertFalse(LuaScriptFolderContent.isImagePath("my img/hud.png"))
        assertFalse(LuaScriptFolderContent.isImagePath("img/hud.jpg"))
    }

    @Test
    fun walkFindsModulesInSubfoldersAndImagesEverywhere() {
        val tree = FakeTree(
            mapOf(
                "" to listOf("main.lua", "hud.png", "lib/", "img/", "notes.txt"),
                "lib" to listOf("util.lua", "init.lua", "deep/"),
                "lib/deep" to listOf("thing.lua"),
                "img" to listOf("a.png", "b.png"),
            )
        )

        val result = walk(tree)

        assertEquals(
            listOf("lib.deep.thing" to "lib/deep/thing.lua", "lib" to "lib/init.lua", "lib.util" to "lib/util.lua"),
            result.modules.map { it.name to it.file.path },
        )
        assertEquals(listOf("hud.png", "img/a.png", "img/b.png"), result.images.map { it.path })
        assertFalse(result.gaveUp)
    }

    @Test
    fun walkSkipsFoldersWithOddNames() {
        val tree = FakeTree(
            mapOf(
                "" to listOf("my lib/", ".git/", "lib/"),
                "my lib" to listOf("util.lua"),
                ".git" to listOf("config.lua"),
                "lib" to listOf("util.lua"),
            )
        )

        val result = walk(tree)

        assertEquals(listOf("lib.util"), result.modules.map { it.name })
        assertEquals(listOf("", "lib"), tree.listed)
    }

    @Test
    fun walkStopsAtFourLevels() {
        val tree = FakeTree(
            mapOf(
                "" to listOf("a/"),
                "a" to listOf("b/", "one.lua"),
                "a/b" to listOf("c/"),
                "a/b/c" to listOf("d/"),
                "a/b/c/d" to listOf("e/", "four.lua"),
                "a/b/c/d/e" to listOf("five.lua"),
            )
        )

        val result = walk(tree)

        assertEquals(listOf("a.b.c.d.four", "a.one"), result.modules.map { it.name })
        assertFalse("a/b/c/d/e" in tree.listed)
    }

    @Test
    fun walkGivesUpAfter64Folders() {
        val folders = (1..100).map { "f$it/" }
        val tree = FakeTree(mapOf("" to folders) + (1..100).associate { "f$it" to listOf("m.lua") })

        val result = walk(tree)

        assertTrue(result.gaveUp)
        assertEquals(LuaScriptFolderContent.MAX_FOLDERS + 1, tree.listed.size)
        assertEquals(LuaScriptFolderContent.MAX_FOLDERS, result.modules.size)
    }

    @Test
    fun walkGivesUpAfterTooManyFiles() {
        val tree = FakeTree(mapOf("" to (1..5000).map { "i$it.png" }))

        val result = walk(tree)

        assertTrue(result.gaveUp)
        assertEquals(LuaScriptFolderContent.MAX_FOUND_FILES, result.images.size)
    }

    @Test
    fun unreadableRootIsNull() {
        assertNull(runBlocking { LuaScriptFolderContent.walk("", FakeTree(emptyMap(), unreadable = setOf(""))::list) })
    }

    @Test
    fun unreadableSubfolderIsSkipped() {
        val tree = FakeTree(mapOf("" to listOf("a/", "b/"), "b" to listOf("x.lua")), unreadable = setOf("a"))

        assertEquals(listOf("b.x"), walk(tree).modules.map { it.name })
    }

    @Test
    fun plainModuleWinsOverInitModule() {
        val tree = FakeTree(mapOf("" to listOf("a/"), "a" to listOf("x/", "x.lua"), "a/x" to listOf("init.lua")))

        assertEquals(listOf("a.x" to "a/x.lua"), walk(tree).modules.map { it.name to it.file.path })
    }

    @Test
    fun sameNameListedTwiceIsOneFile() {
        val tree = FakeTree(mapOf("" to listOf("a/", "a/"), "a" to listOf("x.lua", "x.lua")))

        assertEquals(listOf("a.x"), walk(tree).modules.map { it.name })
        assertEquals(listOf("", "a"), tree.listed)
    }

    /** File contents for [LuaScriptFolderContent.listScripts] by path, recording the paths it read in [read]. */
    private class FakeFiles(private val files: Map<String, String>) {
        val read: MutableList<String> = Collections.synchronizedList(mutableListOf())

        fun readStart(file: LuaScriptFolderContent.FoundFile<String>): ByteArray? {
            read.add(file.path)
            return files[file.handle]?.encodeToByteArray()
        }
    }

    private val modTree = FakeTree(
        mapOf(
            "" to listOf("aim.lua", "hud.png", "pokemon-battle-info/"),
            "pokemon-battle-info" to listOf("battle_info.lua", "pbi/", "img/"),
            "pokemon-battle-info/pbi" to listOf("ui.lua"),
            "pokemon-battle-info/img" to listOf("icons.png"),
        )
    )
    private val modFiles = FakeFiles(
        mapOf(
            "pokemon-battle-info/battle_info.lua" to "-- description: Shows battle info\nlocal ui = require(\"pbi.ui\")\n",
            "pokemon-battle-info/pbi/ui.lua" to "-- UI for battle_info.lua\nlocal M = {}\nreturn M\n",
        )
    )

    @Test
    fun nestedModListsOnlyItsScript() {
        val listing = listScripts(modTree, modFiles)!!

        assertEquals(listOf("aim.lua", "pokemon-battle-info/battle_info.lua"), listing.scripts.map { it.path })
        assertTrue(listing.isComplete)
        // Top-level files are scripts without being read
        assertEquals(listOf("pokemon-battle-info/battle_info.lua", "pokemon-battle-info/pbi/ui.lua"), modFiles.read)
    }

    @Test
    fun nestedModsModuleAndImageHaveTheirFullNames() {
        val result = walk(modTree, setOf("aim.lua", "pokemon-battle-info/battle_info.lua"))

        assertEquals(listOf("pokemon-battle-info.pbi.ui" to "pokemon-battle-info/pbi/ui.lua"), result.modules.map { it.name to it.file.path })
        assertEquals(listOf("hud.png", "pokemon-battle-info/img/icons.png"), result.images.map { it.path })
        assertEquals(listOf("aim.lua"), result.topLevelScripts.map { it.path })
        assertEquals(listOf("pokemon-battle-info/battle_info.lua", "pokemon-battle-info/pbi/ui.lua"), result.scriptCandidates.map { it.path })
    }

    @Test
    fun knownScriptPathsAreNotModules() {
        assertEquals(
            listOf("pokemon-battle-info.battle_info", "pokemon-battle-info.pbi.ui"),
            walk(modTree).modules.map { it.name },
        )
        assertEquals(
            listOf("pokemon-battle-info.pbi.ui"),
            walk(modTree, setOf("pokemon-battle-info/battle_info.lua")).modules.map { it.name },
        )
    }

    @Test
    fun knownScriptsDontCountTowardTheFileCap() {
        // "main.lua" comes after every "i<n>.png" in name order
        val tree = FakeTree(mapOf("" to listOf("mod/"), "mod" to listOf("main.lua") + (1..LuaScriptFolderContent.MAX_FOUND_FILES).map { "i$it.png" }))

        val asScript = walk(tree, setOf("mod/main.lua"))
        assertFalse(asScript.gaveUp)
        assertEquals(LuaScriptFolderContent.MAX_FOUND_FILES, asScript.images.size)
        assertTrue(asScript.modules.isEmpty())

        assertTrue(walk(tree).gaveUp)
    }

    @Test
    fun subfolderScriptNameCanBeAnything() {
        val tree = FakeTree(mapOf("" to listOf("mod/"), "mod" to listOf("My Script.v2.LUA")))
        val files = FakeFiles(mapOf("mod/My Script.v2.LUA" to "-- description: x\n"))

        assertEquals(listOf("mod/My Script.v2.LUA"), listScripts(tree, files)!!.scripts.map { it.path })
    }

    @Test
    fun flatFolderListsItsTopLevelScriptsWithoutReadingThem() {
        val tree = FakeTree(mapOf("" to listOf("b.lua", "A.lua", "notes.txt", "hud.png", "x.LUA")))
        val files = FakeFiles(emptyMap())

        val listing = listScripts(tree, files)!!

        assertEquals(listOf("A.lua", "b.lua", "x.LUA"), listing.scripts.map { it.path })
        assertTrue(listing.isComplete)
        assertTrue(files.read.isEmpty())
    }

    @Test
    fun listingChecksAtMost256SubfolderFiles() {
        val names = (1..300).map { "s" + it.toString().padStart(3, '0') + ".lua" }
        val tree = FakeTree(mapOf("" to listOf("mods/"), "mods" to names))
        val files = FakeFiles(names.associate { "mods/$it" to "-- description: $it\n" })

        val listing = listScripts(tree, files)!!

        assertEquals(LuaScriptFolderContent.MAX_SUBFOLDER_SCRIPT_CANDIDATES, listing.scripts.size)
        assertEquals("mods/s256.lua", listing.scripts.last().path)
        assertEquals(LuaScriptFolderContent.MAX_SUBFOLDER_SCRIPT_CANDIDATES, files.read.size)
        assertFalse(listing.isComplete)
    }

    @Test
    fun listingIsIncompleteWhenAFirstLineCantBeRead() {
        val tree = FakeTree(mapOf("" to listOf("mod/"), "mod" to listOf("a.lua", "b.lua")))
        val files = FakeFiles(mapOf("mod/b.lua" to "-- description: b\n"))

        val listing = listScripts(tree, files)!!

        assertEquals(listOf("mod/b.lua"), listing.scripts.map { it.path })
        assertFalse(listing.isComplete)
    }

    @Test
    fun listingIsIncompleteWhenASubfolderCantBeListed() {
        val tree = FakeTree(mapOf("" to listOf("aim.lua", "a/", "b/"), "b" to listOf("x.lua")), unreadable = setOf("a"))
        val files = FakeFiles(mapOf("b/x.lua" to "-- description: x\n"))

        val listing = listScripts(tree, files)!!

        assertEquals(listOf("aim.lua", "b/x.lua"), listing.scripts.map { it.path })
        assertFalse(listing.isComplete)
    }

    @Test
    fun listingIsIncompleteWhenTheWalkGivesUp() {
        val tree = FakeTree(mapOf("" to (1..100).map { "f$it/" }))

        assertFalse(listScripts(tree, FakeFiles(emptyMap()))!!.isComplete)
    }

    @Test
    fun listingOfAnUnreadableRootIsNull() {
        val tree = FakeTree(emptyMap(), unreadable = setOf(""))

        assertNull(listScripts(tree, FakeFiles(emptyMap())))
    }

    @Test
    fun topLevelScriptsAreListedPastTheFileCap() {
        val tree = FakeTree(mapOf("" to (1..5000).map { "i$it.png" } + "z.lua"))

        val listing = listScripts(tree, FakeFiles(emptyMap()))!!

        assertEquals(listOf("z.lua"), listing.scripts.map { it.path })
        assertFalse(listing.isComplete)
    }

    @Test
    fun moduleBudgetLeavesOutLargeFilesAndStopsAtTheTotal() {
        val budget = LuaScriptFolderContent.ModuleBudget()
        val mb = 1024 * 1024

        // Too large by its listed size: not read, and the others still fit
        assertEquals(LuaScriptFolderContent.REASON_MODULE_TOO_LARGE, budget.checkBeforeRead(mb + 1L))
        assertNull(budget.checkBeforeRead(mb.toLong()))
        assertEquals(mb + 1, budget.readLimit)
        assertNull(budget.take(mb))
        assertNull(budget.checkBeforeRead(null))
        assertNull(budget.take(mb - 10))
        // 10 bytes left: a read of 11 means it doesn't fit, and every later module is left out
        assertEquals(11, budget.readLimit)
        assertNull(budget.checkBeforeRead(20))
        assertEquals(LuaScriptFolderContent.REASON_MODULES_TOO_LARGE, budget.take(11))
        assertEquals(LuaScriptFolderContent.REASON_MODULES_TOO_LARGE, budget.checkBeforeRead(1))
    }

    @Test
    fun moduleBudgetTakesAt256Files() {
        val budget = LuaScriptFolderContent.ModuleBudget()
        repeat(LuaScriptFolderContent.MAX_MODULE_COUNT) {
            assertNull(budget.checkBeforeRead(1))
            assertNull(budget.take(1))
        }
        assertEquals(LuaScriptFolderContent.REASON_TOO_MANY_MODULES, budget.checkBeforeRead(1))
    }

    @Test
    fun moduleOverOneMegabyteFoundByReadingIsTooLarge() {
        val budget = LuaScriptFolderContent.ModuleBudget()
        assertNull(budget.checkBeforeRead(null))
        assertEquals(LuaScriptFolderContent.REASON_MODULE_TOO_LARGE, budget.take(budget.readLimit))
    }

    @Test
    fun imageBudgetCaps() {
        val budget = LuaScriptFolderContent.ImageBudget()

        assertNull(budget.checkBeforeDecode())
        assertEquals(LuaScriptFolderContent.REASON_IMAGE_TOO_LARGE, budget.take(1025, 1))
        repeat(4) {
            assertNull(budget.checkBeforeDecode())
            assertNull(budget.take(1024, 1024))
        }
        assertNull(budget.checkBeforeDecode())
        assertEquals(LuaScriptFolderContent.REASON_IMAGES_TOO_LARGE, budget.take(1, 1))
        assertEquals(LuaScriptFolderContent.REASON_IMAGES_TOO_LARGE, budget.checkBeforeDecode())
    }

    @Test
    fun imageBudgetTakesAt128Files() {
        val budget = LuaScriptFolderContent.ImageBudget()
        repeat(LuaScriptFolderContent.MAX_IMAGE_COUNT) {
            assertNull(budget.checkBeforeDecode())
            assertNull(budget.take(1, 1))
        }
        assertEquals(LuaScriptFolderContent.REASON_TOO_MANY_IMAGES, budget.checkBeforeDecode())
    }

    /** Runs [block] on several threads. */
    private fun <R> runSideBySide(block: suspend () -> R): R = runBlocking(Dispatchers.IO.limitedParallelism(8)) { block() }

    /** Makes a later call of a batch end before an earlier one, for names that end in a number. */
    private fun endInReverseOrder(path: String) {
        val number = path.filter { it.isDigit() }.toIntOrNull() ?: 0
        Thread.sleep((7 - number % 8).toLong())
    }

    private fun describe(result: LuaScriptFolderContent.WalkResult<String>): List<Any> {
        return listOf(
            result.modules.map { it.name to it.file.path },
            result.images.map { it.path },
            result.topLevelScripts.map { it.path },
            result.scriptCandidates.map { it.path },
            result.gaveUp,
            result.skippedFolder,
        )
    }

    @Test
    fun foldersListedSideBySideGiveTheSameWalk() {
        val names = (10..30).map { "f$it" }
        val folders = mapOf("" to names.map { "$it/" } + "main.lua") +
            names.associateWith { listOf("m.lua", "i.png", "sub/") } +
            names.associate { "$it/sub" to listOf("init.lua") }
        val unreadable = setOf("f12", "f20/sub")
        val tree = FakeTree(folders, unreadable)

        val sideBySide = runSideBySide {
            LuaScriptFolderContent.walk("", { path -> endInReverseOrder(path); tree.list(path) })
        }!!

        val expectedModules = names.minus("f12").flatMap { name ->
            listOfNotNull("$name.m" to "$name/m.lua", ("$name.sub" to "$name/sub/init.lua").takeIf { name != "f20" })
        }
        assertEquals(expectedModules, sideBySide.modules.map { it.name to it.file.path })
        assertEquals(names.minus("f12").map { "$it/i.png" }, sideBySide.images.map { it.path })
        assertTrue(sideBySide.skippedFolder)
        assertFalse(sideBySide.gaveUp)
        assertEquals(describe(walk(FakeTree(folders, unreadable))), describe(sideBySide))
    }

    @Test
    fun fileCapHitInTheMiddleOfALevelLeavesOutTheFoldersAfterIt() {
        val images = (1..LuaScriptFolderContent.MAX_FOUND_FILES).map { "i$it.png" }
        // "b" goes past the cap, so "c" and the unreadable "d" are never looked at
        val tree = FakeTree(
            mapOf("" to listOf("a/", "b/", "c/", "d/"), "a" to images.drop(1), "b" to listOf("x.png", "y.lua", "z.lua"), "c" to listOf("s.lua")),
            unreadable = setOf("d"),
        )

        val result = walk(tree)

        assertTrue(result.gaveUp)
        assertFalse(result.skippedFolder)
        assertEquals(LuaScriptFolderContent.MAX_FOUND_FILES, result.images.size)
        assertTrue(result.modules.isEmpty())
        assertEquals(listOf("b/y.lua", "b/z.lua"), result.scriptCandidates.map { it.path })
    }

    @Test
    fun folderCapHitInTheMiddleOfALevelListsTheFirstOnes() {
        // 40 folders, then 24 of their 40 subfolders
        val names = (10..49).map { "f$it" }
        val tree = FakeTree(mapOf("" to names.map { "$it/" }) + names.associateWith { listOf("sub/") } + names.associate { "$it/sub" to listOf("m.lua") })

        val result = walk(tree)

        assertTrue(result.gaveUp)
        assertEquals(names.take(24).map { "$it.sub.m" }, result.modules.map { it.name })
        assertEquals(LuaScriptFolderContent.MAX_FOLDERS + 1, tree.listed.size)
    }

    @Test
    fun exactlyTheMostFoldersIsNotGivingUp() {
        val names = (1..LuaScriptFolderContent.MAX_FOLDERS).map { "f$it" }

        assertFalse(walk(FakeTree(mapOf("" to names.map { "$it/" }) + names.associateWith { listOf("m.lua") })).gaveUp)
    }

    @Test
    fun firstLinesReadSideBySideKeepTheOrderAndSkipAFailedFile() {
        val names = (10..40).map { "s$it.lua" }
        val tree = FakeTree(mapOf("" to listOf("mods/"), "mods" to names))
        val files = FakeFiles(names.minus("s17.lua").associate { "mods/$it" to if (it == "s20.lua") "-- a module\n" else "-- description: $it\n" })

        val listing = runSideBySide {
            LuaScriptFolderContent.listScripts("", tree::list, { file -> endInReverseOrder(file.path); files.readStart(file) })
        }!!

        assertEquals(names.minus(setOf("s17.lua", "s20.lua")).map { "mods/$it" }, listing.scripts.map { it.path })
        assertFalse(listing.isComplete)
    }

    @Test
    fun walkOnAFinishedListingListsNothingAgain() {
        val listing = listScripts(modTree, modFiles)!!
        val listedBefore = modTree.listed.toList()
        val scriptPaths = setOf("pokemon-battle-info/battle_info.lua")

        val fromListing = runBlocking { LuaScriptFolderContent.walk("", { listing.folders[it] ?: modTree.list(it) }, scriptPaths) }!!

        assertEquals(listedBefore, modTree.listed.toList())
        assertEquals(describe(walk(modTree, scriptPaths)), describe(fromListing))
    }

    @Test
    fun unreadableFolderIsNotKeptInTheListing() {
        val tree = FakeTree(mapOf("" to listOf("a/", "b/"), "b" to listOf("x.lua")), unreadable = setOf("a"))

        assertEquals(setOf("", "b"), listScripts(tree, FakeFiles(emptyMap()))!!.folders.keys)
    }

    /** A module file for [LuaScriptFolderContent.readModules], with a null [size] for one that can't be read. */
    private class FakeModule(val listedSize: Long?, val size: Int?)

    private fun toModules(files: List<FakeModule>): List<LuaScriptFolderContent.Module<Int>> {
        return files.mapIndexed { index, file -> LuaScriptFolderContent.Module("m$index", FoundFile("mods/m$index.lua", file.listedSize, index)) }
    }

    private fun describe(modules: List<LuaScriptModule>) = modules.map { Triple(it.path, it.source?.size, it.leftOutReason) }

    /** What reading one module after the other gives. */
    private fun readOneByOne(files: List<FakeModule>): List<Triple<String, Int?, String?>> {
        val budget = LuaScriptFolderContent.ModuleBudget()
        return toModules(files).map { module ->
            val path = module.file.path
            budget.checkBeforeRead(module.file.size)?.let { return@map Triple(path, null, it) }
            val size = files[module.file.handle].size?.let { minOf(it, budget.readLimit) }
                ?: return@map Triple(path, null, LuaScriptFolderContent.REASON_UNREADABLE)
            val reason = budget.take(size)
            Triple(path, size.takeIf { reason == null }, reason)
        }
    }

    @Test
    fun modulesReadInBatchesGetTheSameResultAsOneByOne() {
        val random = Random(1)
        repeat(300) {
            val largest = listOf(20_000, 200_000, 600_000, 1_100_000).random(random)
            val files = List(random.nextInt(1, if (largest == 20_000) 300 else 40)) {
                val size = random.nextInt(largest)
                // A provider can leave the size out or give an old one
                val listedSize = listOf(size.toLong(), null, 10L).random(random)
                FakeModule(listedSize, size.takeIf { random.nextInt(10) > 0 })
            }

            val modules = runBlocking {
                LuaScriptFolderContent.readModules(toModules(files)) { file, limit -> files[file.handle].size?.let { ByteArray(minOf(it, limit)) } }
            }

            assertEquals(readOneByOne(files), describe(modules))
        }
    }

    @Test
    fun moduleBudgetGoesInPathOrderAcrossBatches() {
        val mb = 1024 * 1024
        // The total is full at m9, in the second batch; the small ones after it are left out as well, also the one read beside it
        val sizes = List(8) { 200 * 1024 } + listOf(300 * 1024, 200 * 1024) + List(20) { 10 }
        val read = Collections.synchronizedList(mutableListOf<Int>())

        val modules = runSideBySide {
            LuaScriptFolderContent.readModules(toModules(sizes.map { FakeModule(null, it) })) { file, limit ->
                endInReverseOrder(file.path)
                read.add(file.handle)
                ByteArray(minOf(sizes[file.handle], limit)) { file.handle.toByte() }
            }
        }

        assertEquals((0..8).toList(), modules.filter { it.source != null }.map { it.source!!.first().toInt() })
        assertEquals(List(9) { null } + List(21) { LuaScriptFolderContent.REASON_MODULES_TOO_LARGE }, modules.map { it.leftOutReason })
        assertTrue(modules.sumOf { it.source?.size ?: 0 } <= 2 * mb)
        // Nothing is read after the batch that filled the budget
        assertEquals((0..15).toList(), read.sorted())
    }
}
