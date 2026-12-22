package me.magnum.melonds.impl.roms

import java.io.InputStream
import java.security.MessageDigest

/** The hash RetroAchievements gives a GBA game (console 5): the MD5 of the whole ROM file, as rcheevos' rhash computes it. */
object GbaRomHash {
    // The largest GBA cartridge; a bigger file is no GBA game RetroAchievements knows
    const val MAX_ROM_BYTES = 32L * 1024 * 1024
    private const val BUFFER_SIZE = 64 * 1024

    /** The lower-case hex MD5 of what [stream] holds up to its end, or "" when that is more than [MAX_ROM_BYTES]. */
    fun compute(stream: InputStream): String {
        val digest = MessageDigest.getInstance("MD5")
        val buffer = ByteArray(BUFFER_SIZE)
        var total = 0L
        while (true) {
            val read = stream.read(buffer)
            if (read < 0) {
                break
            }
            total += read
            if (total > MAX_ROM_BYTES) {
                return ""
            }
            digest.update(buffer, 0, read)
        }
        return digest.digest().joinToString("") { "%02x".format(it.toInt() and 0xFF) }
    }
}
