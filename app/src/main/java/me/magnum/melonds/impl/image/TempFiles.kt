package me.magnum.melonds.impl.image

import java.io.File

/** Makes temp files next to their targets, each with a name of its own, since a cancelled sync can still be writing when the next one starts. */
class TempFiles {

    private companion object {
        const val SUFFIX = ".tmp"
    }

    private var hasDeletedLeftovers = false

    /** A new temp file in [target]'s folder, which a rename turns into [target]. */
    @Synchronized
    fun create(target: File): File {
        val dir = target.absoluteFile.parentFile
        dir?.mkdirs()
        if (!hasDeletedLeftovers) {
            // Before this process made any, all there are come from one that was killed
            dir?.listFiles { file -> file.name.endsWith(SUFFIX) }?.forEach { it.delete() }
            hasDeletedLeftovers = true
        }
        return File.createTempFile("${target.name}-", SUFFIX, dir)
    }
}
