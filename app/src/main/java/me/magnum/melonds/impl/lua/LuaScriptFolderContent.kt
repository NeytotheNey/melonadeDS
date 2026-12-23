package me.magnum.melonds.impl.lua

import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import me.magnum.melonds.domain.model.emulator.LuaScriptModule
import java.util.concurrent.ConcurrentHashMap

/** Rules for which files in a linked folder are scripts, modules and PNG images, free of Android for unit tests. */
object LuaScriptFolderContent {

    const val MAX_DEPTH = 4
    const val MAX_FOLDERS = 64
    // Modules and images the walk finds before it gives up, so a folder with thousands of files can't hold up the launch
    const val MAX_FOUND_FILES = 4096
    // Subfolder `.lua` files whose first line a listing reads to tell scripts from modules
    const val MAX_SUBFOLDER_SCRIPT_CANDIDATES = 256
    // Modules read side by side, so also the most held in memory past the budget
    const val MODULE_BATCH_SIZE = 8

    private const val MEGA = 1024 * 1024

    const val MAX_MODULE_SIZE = MEGA
    const val MAX_MODULES_SIZE = 2 * MEGA
    const val MAX_MODULE_COUNT = 256

    const val MAX_IMAGE_SIDE = 1024
    const val MAX_IMAGE_COUNT = 128
    const val MAX_IMAGE_PIXELS = 4 * MEGA

    // Shown after "module 'x' wasn't loaded: " and "image 'x' wasn't loaded: "
    const val REASON_MODULE_TOO_LARGE = "modules are limited to ${MAX_MODULE_SIZE / MEGA} MB each"
    const val REASON_MODULES_TOO_LARGE = "modules are limited to ${MAX_MODULES_SIZE / MEGA} MB in total"
    const val REASON_TOO_MANY_MODULES = "modules are limited to $MAX_MODULE_COUNT files"
    const val REASON_IMAGE_TOO_LARGE = "images are limited to ${MAX_IMAGE_SIDE}x$MAX_IMAGE_SIDE pixels each"
    const val REASON_IMAGES_TOO_LARGE = "images are limited to ${MAX_IMAGE_PIXELS / MEGA}M pixels in total"
    const val REASON_TOO_MANY_IMAGES = "images are limited to $MAX_IMAGE_COUNT files"
    const val REASON_UNREADABLE = "the file couldn't be read"
    const val REASON_NOT_AN_IMAGE = "the file couldn't be read as an image"

    const val LUA_EXTENSION = ".lua"
    private const val PNG_EXTENSION = ".png"
    private const val INIT_MODULE = "init"
    private val NAME_PART = Regex("[A-Za-z0-9_-]+")

    /** Order by name: case-insensitive, then by exact name for ties. */
    val NAME_ORDER: Comparator<String> = compareBy(String.CASE_INSENSITIVE_ORDER) { name: String -> name }.thenBy { it }

    /** An entry of a folder listing, with the [handle] the lister needs to list or read it later. */
    class Child<T>(val name: String, val isFolder: Boolean, val size: Long?, val handle: T)

    /** A script, module or image found by [walk], with its [path] relative to the linked folder. */
    class FoundFile<T>(val path: String, val size: Long?, val handle: T)

    class Module<T>(val name: String, val file: FoundFile<T>)

    /** What [walk] found, each list in path order; [gaveUp] means a cap stopped it, [skippedFolder] an unreadable subfolder. */
    class WalkResult<T>(
        val modules: List<Module<T>>,
        val images: List<FoundFile<T>>,
        val topLevelScripts: List<FoundFile<T>>,
        val scriptCandidates: List<FoundFile<T>>,
        val gaveUp: Boolean,
        val skippedFolder: Boolean,
    )

    /** The scripts a listing found, in path order; [isComplete] is false when some could be missing, [folders] has the children of each folder it listed. */
    class ScriptListing<T : Any>(val scripts: List<FoundFile<T>>, val isComplete: Boolean, val folders: Map<T, List<Child<T>>>)

    fun isNamePartAllowed(part: String): Boolean {
        return NAME_PART.matches(part)
    }

    /** Whether [fileName] is a script or module file. */
    fun isLuaScriptName(fileName: String): Boolean {
        return fileName.endsWith(LUA_EXTENSION, ignoreCase = true)
    }

    /** The module name `require` uses for [path] (`lib/util.lua` is `lib.util`), or null for a top-level script or bad part. */
    fun getModuleName(path: String): String? {
        val parts = path.split('/')
        if (parts.size < 2) {
            return null
        }
        val folders = parts.dropLast(1)
        val baseName = removeExtension(parts.last(), LUA_EXTENSION) ?: return null
        if (!folders.all { isNamePartAllowed(it) } || !isNamePartAllowed(baseName)) {
            return null
        }
        return if (baseName == INIT_MODULE) folders.joinToString(".") else (folders + baseName).joinToString(".")
    }

    /** Whether the file at [path] is an image scripts can load. */
    fun isImagePath(path: String): Boolean {
        val parts = path.split('/')
        val baseName = removeExtension(parts.last(), PNG_EXTENSION) ?: return false
        return parts.dropLast(1).all { isNamePartAllowed(it) } && isNamePartAllowed(baseName)
    }

    private fun removeExtension(fileName: String, extension: String): String? {
        if (!fileName.endsWith(extension, ignoreCase = true)) {
            return null
        }
        return fileName.dropLast(extension.length)
    }

    /** [transform] of each item side by side, in the items' order; the caller's dispatcher limits how many run at once. */
    suspend fun <A, B> mapSideBySide(items: List<A>, transform: (A) -> B): List<B> = coroutineScope {
        items.map { async { transform(it) } }.awaitAll()
    }

    /** Walks breadth first from [root] within [MAX_DEPTH] and [MAX_FOLDERS]; skips unreadable folders, null for an unreadable root. */
    suspend fun <T> walk(root: T, listChildren: (T) -> List<Child<T>>?, scriptPaths: Set<String> = emptySet()): WalkResult<T>? {
        val rootChildren = listChildren(root) ?: return null

        val modules = mutableListOf<Module<T>>()
        val images = mutableListOf<FoundFile<T>>()
        val topLevelScripts = mutableListOf<FoundFile<T>>()
        val scriptCandidates = mutableListOf<FoundFile<T>>()
        // The next level's folders, with their path and depth (1 for the root's subfolders)
        val folders = mutableListOf<Triple<T, String, Int>>()
        var listedFolderCount = 0
        var gaveUp = false
        var skippedFolder = false

        fun addChildren(children: List<Child<T>>, folderPath: String, depth: Int) {
            // Some providers list two documents with the same name, and only the first one counts
            for (child in children.distinctBy { it.name }.sortedWith(compareBy(NAME_ORDER) { it.name })) {
                val path = if (folderPath.isEmpty()) child.name else "$folderPath/${child.name}"
                if (child.isFolder) {
                    if (depth < MAX_DEPTH && isNamePartAllowed(child.name)) {
                        folders.add(Triple(child.handle, path, depth + 1))
                    }
                    continue
                }

                if (isLuaScriptName(child.name)) {
                    val scriptFile = FoundFile(path, child.size, child.handle)
                    if (depth == 0) {
                        topLevelScripts.add(scriptFile)
                        continue
                    }
                    scriptCandidates.add(scriptFile)
                    if (path in scriptPaths) {
                        continue
                    }
                }

                val moduleName = if (depth > 0) getModuleName(path) else null
                val isImage = moduleName == null && isImagePath(path)
                if (moduleName == null && !isImage) {
                    continue
                }
                // The rest of the folder is still gone through for its scripts
                if (modules.size + images.size >= MAX_FOUND_FILES) {
                    gaveUp = true
                    continue
                }
                val file = FoundFile(path, child.size, child.handle)
                if (moduleName != null) {
                    modules.add(Module(moduleName, file))
                } else {
                    images.add(file)
                }
            }
        }

        addChildren(rootChildren, "", 0)
        while (!gaveUp && folders.isNotEmpty()) {
            val level = folders.toList()
            folders.clear()
            val foldersToList = level.take(MAX_FOLDERS - listedFolderCount)
            listedFolderCount += foldersToList.size
            val childLists = mapSideBySide(foldersToList) { (folder, _, _) -> listChildren(folder) }
            // Added one by one in the level's order, so a cap stops the walk where listing one by one would
            for ((index, children) in childLists.withIndex()) {
                if (gaveUp) {
                    break
                }
                val (_, path, depth) = foldersToList[index]
                if (children == null) {
                    skippedFolder = true
                } else {
                    addChildren(children, path, depth)
                }
            }
            if (foldersToList.size < level.size) {
                gaveUp = true
            }
        }

        val pathOrder = compareBy<FoundFile<T>, String>(NAME_ORDER) { it.path }
        return WalkResult(
            modules = pickModules(modules).sortedWith(compareBy(NAME_ORDER) { it.file.path }),
            images = images.sortedWith(pathOrder),
            topLevelScripts = topLevelScripts.sortedWith(pathOrder),
            scriptCandidates = scriptCandidates.sortedWith(pathOrder),
            gaveUp = gaveUp,
            skippedFolder = skippedFolder,
        )
    }

    /** The folder's scripts, or null if the root can't be listed; the listing is incomplete when a cap or a read failure hit. */
    suspend fun <T : Any> listScripts(root: T, listChildren: (T) -> List<Child<T>>?, readStart: (FoundFile<T>) -> ByteArray?): ScriptListing<T>? {
        val folders = ConcurrentHashMap<T, List<Child<T>>>()
        val walk = walk(root, { folder -> listChildren(folder)?.also { folders[folder] = it } }) ?: return null

        val scripts = mutableListOf<FoundFile<T>>()
        scripts.addAll(walk.topLevelScripts)
        var isComplete = !walk.gaveUp && !walk.skippedFolder && walk.scriptCandidates.size <= MAX_SUBFOLDER_SCRIPT_CANDIDATES
        val candidates = walk.scriptCandidates.take(MAX_SUBFOLDER_SCRIPT_CANDIDATES)
        for ((candidate, start) in candidates.zip(mapSideBySide(candidates, readStart))) {
            if (start == null) {
                isComplete = false
            } else if (LuaScriptHeaderParser.startsWithDescription(start)) {
                scripts.add(candidate)
            }
        }
        return ScriptListing(scripts.sortedWith(compareBy(NAME_ORDER) { it.path }), isComplete, folders)
    }

    /** Reads [modules] in batches but takes them in path order, so the caps give the same result as one by one; [read] gets the most bytes to read. */
    suspend fun <T> readModules(modules: List<Module<T>>, read: (FoundFile<T>, Int) -> ByteArray?): List<LuaScriptModule> {
        val budget = ModuleBudget()
        return modules.chunked(MODULE_BATCH_SIZE).flatMap { batch ->
            val readLimit = budget.readLimit
            val checkedBatch = batch.map { it to budget.checkBeforeRead(it.file.size) }
            val sources = mapSideBySide(checkedBatch) { (module, reason) -> if (reason == null) read(module.file, readLimit) else null }
            checkedBatch.zip(sources) { (module, reasonBeforeRead), source ->
                val reason = reasonBeforeRead ?: budget.takeFromBatch(source?.size)
                LuaScriptModule(module.name, module.file.path, if (reason == null) source else null, reason)
            }
        }
    }

    /** One file per module name: `x.lua` wins over `x/init.lua` as in Lua's search order, else the first path wins. */
    private fun <T> pickModules(modules: List<Module<T>>): List<Module<T>> {
        val order = compareBy<Module<T>> { removeExtension(it.file.path.substringAfterLast('/'), LUA_EXTENSION) == INIT_MODULE }
            .thenBy(NAME_ORDER) { it.file.path }
        return modules.sortedWith(order).distinctBy { it.name }
    }

    /** Takes modules in path order until a cap is hit; after the first that doesn't fit, later ones are left out. */
    class ModuleBudget {
        private var consideredCount = 0
        private var bytesLeft = MAX_MODULES_SIZE
        private var isFull = false

        /** Why the next module is left out before reading it, or null to read it. */
        fun checkBeforeRead(listedSize: Long?): String? {
            if (consideredCount >= MAX_MODULE_COUNT) {
                return REASON_TOO_MANY_MODULES
            }
            consideredCount++
            return when {
                listedSize != null && listedSize > MAX_MODULE_SIZE -> REASON_MODULE_TOO_LARGE
                isFull -> REASON_MODULES_TOO_LARGE
                else -> null
            }
        }

        /** The most bytes to read of a module: one past what could still be taken, so an oversize module isn't read whole. */
        val readLimit: Int get() = minOf(MAX_MODULE_SIZE, bytesLeft) + 1

        /** Takes a module of [size] bytes, returning null if it fits or why it doesn't. */
        fun take(size: Int): String? {
            if (size <= MAX_MODULE_SIZE && size <= bytesLeft) {
                bytesLeft -= size
                return null
            }

            isFull = true
            return if (size > MAX_MODULE_SIZE) REASON_MODULE_TOO_LARGE else REASON_MODULES_TOO_LARGE
        }

        /** [take] for a module read before the ones ahead of it were taken; a null [size] is one that couldn't be read. */
        fun takeFromBatch(size: Int?): String? {
            return when {
                isFull -> REASON_MODULES_TOO_LARGE
                size == null -> REASON_UNREADABLE
                // Cut to what a read made now would give, since the batch was read with an older, higher limit
                else -> take(minOf(size, readLimit))
            }
        }
    }

    /** Takes images in path order until a cap is hit, like [ModuleBudget]. */
    class ImageBudget {
        private var consideredCount = 0
        private var pixelsLeft = MAX_IMAGE_PIXELS
        private var isFull = false

        fun checkBeforeDecode(): String? {
            if (consideredCount >= MAX_IMAGE_COUNT) {
                return REASON_TOO_MANY_IMAGES
            }
            consideredCount++
            return if (isFull) REASON_IMAGES_TOO_LARGE else null
        }

        /** Takes an image of [width] x [height] pixels, returning null if it fits or why it doesn't. */
        fun take(width: Int, height: Int): String? {
            if (width > MAX_IMAGE_SIDE || height > MAX_IMAGE_SIDE) {
                return REASON_IMAGE_TOO_LARGE
            }
            val pixelCount = width * height
            if (pixelCount > pixelsLeft) {
                isFull = true
                return REASON_IMAGES_TOO_LARGE
            }
            pixelsLeft -= pixelCount
            return null
        }
    }
}
