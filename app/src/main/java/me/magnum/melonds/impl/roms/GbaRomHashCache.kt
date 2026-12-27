package me.magnum.melonds.impl.roms

import android.net.Uri
import androidx.documentfile.provider.DocumentFile
import kotlinx.serialization.Serializable
import kotlinx.serialization.builtins.ListSerializer
import kotlinx.serialization.json.Json
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.utils.sizeIfFileExists
import me.magnum.melonds.utils.writeFileAtomically
import java.io.File
import java.io.IOException

/** One hash of each GBA ROM file, the RetroAchievements one unless [hashPattern] says otherwise, kept in [file] by URI, size and last change, so a ROM is read in full only once. */
class GbaRomHashCache(private val json: Json, private val file: File, private val hashPattern: Regex = MD5_PATTERN) {

    companion object {
        // About 200 bytes an entry, so this holds far more ROMs than a library has
        const val MAX_ENTRIES = 8192
        const val MAX_FILE_BYTES = 4L * 1024 * 1024
        private val MD5_PATTERN = Regex("[0-9a-f]{32}")
    }

    @Serializable
    private data class Entry(val uri: String, val size: Long, val lastModified: Long, val hash: String)

    private val listSerializer = ListSerializer(Entry.serializer())
    // Guarded by this; insertion order, so the oldest entry goes first when full
    private var entries: LinkedHashMap<String, Entry>? = null

    /** The hash kept for [uri] at this [size] and [lastModified], else the one [compute] gives, which is then kept; an unknown size or time keeps nothing. */
    @Synchronized
    fun getOrCompute(uri: String, size: Long, lastModified: Long, compute: () -> String): String {
        // A provider may give no size or time (a FileProvider has no last change), and then another ROM of the same size would match
        if (size <= 0L || lastModified <= 0L) {
            return compute()
        }
        val loaded = entries ?: readFile().also { entries = it }
        loaded[uri]?.takeIf { it.size == size && it.lastModified == lastModified }?.let { return it.hash }

        val hash = compute()
        loaded.remove(uri)
        loaded[uri] = Entry(uri, size, lastModified, hash)
        while (loaded.size > MAX_ENTRIES) {
            loaded.remove(loaded.keys.first())
        }
        writeFile(loaded.values.toList())
        return hash
    }

    /** As the other [getOrCompute], keyed by [document]'s size and last change; without a document nothing is kept. */
    fun getOrCompute(uri: Uri, document: DocumentFile?, compute: () -> String): String {
        if (document == null) {
            return compute()
        }
        return getOrCompute(uri.toString(), document.length(), document.lastModified(), compute)
    }

    private fun readFile(): LinkedHashMap<String, Entry> {
        val result = LinkedHashMap<String, Entry>()
        try {
            val size = sizeIfFileExists(file) ?: return result
            if (size > MAX_FILE_BYTES) {
                return result
            }
            json.decodeFromString(listSerializer, file.readText())
                .filter { it.hash.isEmpty() || hashPattern.matches(it.hash) }
                .takeLast(MAX_ENTRIES)
                .associateByTo(result) { it.uri }
        } catch (_: IOException) {
            // An unreadable cache only costs reading the ROMs again
            result.clear()
        } catch (_: IllegalArgumentException) {
            // A SerializationException too: a broken file reads as empty
            result.clear()
        }
        return result
    }

    private fun writeFile(list: List<Entry>) {
        try {
            file.parentFile?.mkdirs()
            writeFileAtomically(file) { output ->
                output.write(json.encodeToString(listSerializer, list).toByteArray())
                true
            }
        } catch (e: IOException) {
            DebugLog.warn(DebugLog.TAG, "Could not write the GBA ROM hash cache", e)
        }
    }
}
