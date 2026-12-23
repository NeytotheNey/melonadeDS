package me.magnum.melonds.impl.lua

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.provider.DocumentsContract
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import me.magnum.melonds.domain.model.emulator.LuaScriptHeader
import me.magnum.melonds.domain.model.emulator.LuaScriptImage
import me.magnum.melonds.domain.model.emulator.LuaScriptModule
import me.magnum.melonds.domain.model.rom.config.RomLuaScript
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.impl.diagnostics.LaunchStepLog
import me.magnum.melonds.impl.diagnostics.LogTags
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream

/** Logcat tag of the Kotlin side of Lua scripting, shared with the native side. */
internal const val LUA_LOG_TAG = LogTags.LUA

/** Reads each game's Lua scripts from its linked folder; the app never writes there and native never opens script files. */
class LuaScriptStorage(private val context: Context) {

    /** A script in a linked folder; [name] is its path in it (`aim.lua`, `my-mod/main.lua`). */
    class ScriptFile(val name: String, val uri: Uri)

    /** The scripts in a linked folder in path order; [isComplete] is false when some could be missing, [folders] has each listed folder's children by document ID. */
    class ScriptListing(val scripts: List<ScriptFile>, val isComplete: Boolean, val folders: Map<String, List<LuaScriptFolderContent.Child<String>>>)

    /** What a launch reads from the linked folder: the [scripts] to run, how reading each went, and the modules and images. */
    class LaunchScripts(val scripts: List<RomLuaScript>, val readResults: List<Pair<String, ReadResult>>, val folderContent: FolderContent?)

    sealed class ReadResult {
        class Success(val source: ByteArray) : ReadResult()
        data object FolderNotFound : ReadResult()
        data object FileNotFound : ReadResult()
        data object TooLarge : ReadResult()
        data object Failed : ReadResult()
    }

    // Each open waits on the provider, so a few run at once
    private val folderDispatcher = Dispatchers.IO.limitedParallelism(MAX_PARALLEL_READS)

    /** The folder's scripts, or null if unreadable. */
    suspend fun listScripts(folderUri: Uri): ScriptListing? = withContext(folderDispatcher) {
        try {
            // Checked first because some providers list a missing folder as empty (and isDirectory is false once the permission is gone)
            val folder = DocumentFile.fromTreeUri(context, folderUri)?.takeIf { it.isDirectory } ?: return@withContext null
            val treeUri = folder.uri
            val listing = LuaScriptFolderContent.listScripts(
                DocumentsContract.getDocumentId(treeUri),
                { documentId -> listFolder(treeUri, documentId) },
                { file -> readDocument(DocumentsContract.buildDocumentUriUsingTree(treeUri, file.handle), LuaScriptHeaderParser.FIRST_LINE_READ_LIMIT) },
            ) ?: return@withContext null
            if (!listing.isComplete) {
                DebugLog.warn(LUA_LOG_TAG, "The script folder couldn't be listed whole: scripts in its subfolders that aren't listed are kept")
            }
            val scripts = listing.scripts.map { ScriptFile(it.path, DocumentsContract.buildDocumentUriUsingTree(treeUri, it.handle)) }
            ScriptListing(scripts, listing.isComplete, listing.folders)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not list the script folder", e)
            null
        }
    }

    /** [listChildren] for a walk, where a folder that fails to list is skipped, not fatal. */
    private fun listFolder(treeUri: Uri, documentId: String): List<LuaScriptFolderContent.Child<String>>? {
        return try {
            listChildren(treeUri, documentId)
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not list a folder in the script folder", e)
            null
        }
    }

    /** Lists one folder of [treeUri] with a single query using document IDs as handles; null if the list is incomplete. */
    private fun listChildren(treeUri: Uri, documentId: String): List<LuaScriptFolderContent.Child<String>>? {
        // One query instead of DocumentFile's two calls per file, which are slow in a big folder
        val childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, documentId)
        val projection = arrayOf(
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE,
        )
        return context.contentResolver.query(childrenUri, projection, null, null, null)?.use { cursor ->
            // A partial or failed cloud listing isn't the folder's content, so it counts as unreadable and the script list is kept
            val extras = cursor.extras
            if (extras?.getBoolean(DocumentsContract.EXTRA_LOADING) == true || extras?.getString(DocumentsContract.EXTRA_ERROR) != null) {
                return null
            }
            buildList {
                while (cursor.moveToNext()) {
                    val childDocumentId = cursor.getString(0) ?: continue
                    val name = cursor.getString(1) ?: continue
                    val isFolder = cursor.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR
                    val size = if (cursor.isNull(3)) null else cursor.getLong(3)
                    add(LuaScriptFolderContent.Child(name, isFolder, size, childDocumentId))
                }
            }
        }
    }

    class FolderContent(val modules: List<LuaScriptModule>, val images: List<LuaScriptImage>)

    /** Reads the enabled [scripts] and, if any is readable, the folder's modules and images, listing it again only if [listing] can't be used. */
    suspend fun readForLaunch(folderUri: Uri?, listing: ScriptListing?, scripts: List<RomLuaScript>): LaunchScripts {
        if (scripts.isEmpty()) {
            return LaunchScripts(emptyList(), emptyList(), null)
        }
        val fileNames = scripts.map { it.fileName }
        // A read error or a hidden folder can pass, so a listing that shows one gets a second try
        val currentListing = listing?.takeIf { it.isComplete && !isSuspiciouslyEmpty(it, fileNames) } ?: folderUri?.let { listScripts(it) }
        val readResults = readScripts(currentListing, fileNames)
        LaunchStepLog.mark("script sources read")
        val hasReadScript = readResults.any { (_, result) -> result is ReadResult.Success }
        val folderContent = if (folderUri != null && hasReadScript) readFolderContent(folderUri, currentListing, fileNames.toSet()) else null
        LaunchStepLog.mark("script folder content read")
        return LaunchScripts(scripts, readResults, folderContent)
    }

    private fun isSuspiciouslyEmpty(listing: ScriptListing, fileNames: List<String>): Boolean {
        return LuaScriptFolderSync.isSuspiciouslyEmpty(fileNames.size, listing.scripts.map { it.name })
    }

    /** Reads and decodes the scripts' modules and images, or null if unreadable; only a whole [listing] is used instead of a new one. */
    private suspend fun readFolderContent(folderUri: Uri, listing: ScriptListing?, scriptPaths: Set<String>): FolderContent? = withContext(folderDispatcher) {
        try {
            val listedFolders = listing?.takeIf { it.isComplete }?.folders.orEmpty()
            val folder = DocumentFile.fromTreeUri(context, folderUri)?.takeIf { listedFolders.isNotEmpty() || it.isDirectory } ?: return@withContext null
            val treeUri = folder.uri
            val walk = LuaScriptFolderContent.walk(
                DocumentsContract.getDocumentId(treeUri),
                { documentId -> listedFolders[documentId] ?: listFolder(treeUri, documentId) },
                scriptPaths,
            ) ?: return@withContext null
            if (walk.gaveUp) {
                DebugLog.warn(LUA_LOG_TAG, "The script folder has too many folders or files: the rest are left out")
            }

            val modules = LuaScriptFolderContent.readModules(walk.modules) { file, readLimit ->
                readDocument(DocumentsContract.buildDocumentUriUsingTree(treeUri, file.handle), readLimit)
            }

            val imageBudget = LuaScriptFolderContent.ImageBudget()
            val images = walk.images.map { file ->
                // A cancelled launch waits for this under the session lock
                ensureActive()
                decodeImage(file.path, DocumentsContract.buildDocumentUriUsingTree(treeUri, file.handle), imageBudget)
            }

            FolderContent(modules, images)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not read the script folder's modules and images", e)
            null
        }
    }

    private fun readDocument(uri: Uri, limit: Int): ByteArray? {
        return try {
            context.contentResolver.openInputStream(uri)?.use { readAtMost(it, limit) }
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not read a file in the script folder", e)
            null
        }
    }

    /** Reads the image's size first, so an over-cap image is never decoded, then decodes without premultiplying. */
    private fun decodeImage(path: String, uri: Uri, budget: LuaScriptFolderContent.ImageBudget): LuaScriptImage {
        fun leftOut(reason: String) = LuaScriptImage(path, 0, 0, null, reason)

        budget.checkBeforeDecode()?.let { return leftOut(it) }
        return try {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            // Only fills in the bounds: with inJustDecodeBounds, decodeStream() always returns null
            val boundsStream = context.contentResolver.openInputStream(uri) ?: return leftOut(LuaScriptFolderContent.REASON_UNREADABLE)
            boundsStream.use { BitmapFactory.decodeStream(it, null, bounds) }
            val width = bounds.outWidth
            val height = bounds.outHeight
            if (width <= 0 || height <= 0) {
                return leftOut(LuaScriptFolderContent.REASON_NOT_AN_IMAGE)
            }
            budget.take(width, height)?.let { return leftOut(it) }

            val options = BitmapFactory.Options().apply {
                inPremultiplied = false
                inPreferredConfig = Bitmap.Config.ARGB_8888
                inScaled = false
            }
            val bitmap = context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, options) }
                ?: return leftOut(LuaScriptFolderContent.REASON_NOT_AN_IMAGE)
            try {
                // The file could have changed since its size was read, and the caps were checked against that size
                if (bitmap.width != width || bitmap.height != height) {
                    return leftOut(LuaScriptFolderContent.REASON_NOT_AN_IMAGE)
                }
                val pixels = IntArray(width * height)
                bitmap.getPixels(pixels, 0, width, 0, 0, width, height)
                LuaScriptImage(path, width, height, pixels, null)
            } finally {
                bitmap.recycle()
            }
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not decode the image $path", e)
            leftOut(LuaScriptFolderContent.REASON_NOT_AN_IMAGE)
        } catch (e: OutOfMemoryError) {
            DebugLog.warn(LUA_LOG_TAG, "Not enough memory to decode the image $path", e)
            leftOut(LuaScriptFolderContent.REASON_NOT_AN_IMAGE)
        }
    }

    /** Reads the scripts of [listing], with the results in the order of [fileNames]; no listing or an empty one gives FolderNotFound. */
    private suspend fun readScripts(listing: ScriptListing?, fileNames: List<String>): List<Pair<String, ReadResult>> = withContext(folderDispatcher) {
        val scriptFiles = listing?.takeUnless { isSuspiciouslyEmpty(it, fileNames) }?.scripts?.associateBy { it.name }
        LuaScriptFolderContent.mapSideBySide(fileNames) { fileName ->
            val result = if (scriptFiles == null) {
                ReadResult.FolderNotFound
            } else {
                scriptFiles[fileName]?.let { readScript(it) } ?: ReadResult.FileNotFound
            }
            if (result !is ReadResult.Success) {
                DebugLog.warn(LUA_LOG_TAG, "Skipping Lua script $fileName: $result")
            }
            fileName to result
        }
    }

    private fun readScript(scriptFile: ScriptFile): ReadResult {
        return try {
            // One byte over the limit is enough to know the file is too large, so a huge file is never read whole
            val content = context.contentResolver.openInputStream(scriptFile.uri)?.use { readAtMost(it, MAX_SCRIPT_SIZE + 1) } ?: return ReadResult.Failed
            if (content.size > MAX_SCRIPT_SIZE) ReadResult.TooLarge else ReadResult.Success(content)
        } catch (e: Exception) {
            DebugLog.warn(LUA_LOG_TAG, "Could not read Lua script ${scriptFile.name}", e)
            ReadResult.Failed
        }
    }

    /** The script's header from the start of the file, or null if it can't be read. */
    fun readHeader(scriptFile: ScriptFile): LuaScriptHeader? {
        return try {
            // One byte more than the header limit, so the parser knows the file goes on
            context.contentResolver.openInputStream(scriptFile.uri)?.use { LuaScriptHeaderParser.parse(readAtMost(it, LuaScriptHeaderParser.READ_LIMIT + 1)) }
        } catch (e: Exception) {
            null
        }
    }

    /** Deletes the `files/scripts/` copies made before linked folders. */
    fun deleteOldScriptCopies() {
        val oldScriptsFolder = File(context.filesDir, OLD_SCRIPTS_FOLDER)
        if (oldScriptsFolder.exists() && !oldScriptsFolder.deleteRecursively()) {
            DebugLog.warn(LUA_LOG_TAG, "Could not delete the old script copies")
        }
    }

    private fun readAtMost(inputStream: InputStream, limit: Int): ByteArray {
        val output = ByteArrayOutputStream()
        val buffer = ByteArray(8192)
        while (output.size() < limit) {
            val read = inputStream.read(buffer, 0, minOf(buffer.size, limit - output.size()))
            if (read < 0) {
                break
            }
            output.write(buffer, 0, read)
        }
        return output.toByteArray()
    }

    companion object {
        private const val OLD_SCRIPTS_FOLDER = "scripts"
        private const val MAX_PARALLEL_READS = 8
        const val MAX_SCRIPT_SIZE = 1024 * 1024
    }
}
