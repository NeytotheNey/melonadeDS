package me.magnum.melonds.utils

import java.io.File
import java.io.IOException
import java.io.OutputStream
import java.nio.file.Files
import java.nio.file.NoSuchFileException
import java.nio.file.StandardCopyOption
import java.nio.file.attribute.BasicFileAttributes

private const val TEMP_SUFFIX = ".tmp"

/** Replaces [destination] atomically with what [write] writes; a false return or throw leaves it untouched; returns whether replaced. */
internal fun writeFileAtomically(destination: File, write: (OutputStream) -> Boolean): Boolean {
    val tempFile = File.createTempFile("${destination.name}.", TEMP_SUFFIX, destination.parentFile)
    var isReplaced = false
    try {
        val isWritten = tempFile.outputStream().use { output ->
            val isWritten = write(output)
            if (isWritten) {
                // The rename mustn't reach the disk before the contents do
                output.flush()
                output.fd.sync()
            }
            isWritten
        }
        if (isWritten) {
            Files.move(tempFile.toPath(), destination.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
            isReplaced = true
        }
    } finally {
        if (!isReplaced) {
            tempFile.delete()
        }
    }
    return isReplaced
}

/** The size of [file], or null only if it does not exist; other failures throw. */
internal fun sizeIfFileExists(file: File): Long? {
    val attributes = try {
        Files.readAttributes(file.toPath(), BasicFileAttributes::class.java)
    } catch (_: NoSuchFileException) {
        return null
    }
    if (!attributes.isRegularFile) {
        throw IOException("${file.name} isn't a regular file")
    }
    return attributes.size()
}

/** Deletes temp files left by killed writes beside [destination]; call only while no write of it runs. */
internal fun deleteAtomicWriteLeftovers(destination: File) {
    destination.parentFile
        ?.listFiles { file -> file.name.startsWith("${destination.name}.") && file.name.endsWith(TEMP_SUFFIX) }
        ?.forEach { it.delete() }
}

/** Renames [source] to [target], replacing what [target] holds; an absent or empty [source] leaves [target] as it is. Returns false only on failure. */
internal fun moveFolderReplacing(source: File, target: File): Boolean {
    if (source.canonicalFile == target.canonicalFile || source.list().isNullOrEmpty()) {
        return true
    }
    // The target's folder is only deleted once the source has its place; one left here is from a process that was killed
    val aside = File(target.parentFile, "${target.name}.old")
    if (target.exists() && !(aside.deleteRecursively() && target.renameTo(aside))) {
        return false
    }
    if (!source.renameTo(target)) {
        aside.renameTo(target)
        return false
    }
    aside.deleteRecursively()
    return true
}
