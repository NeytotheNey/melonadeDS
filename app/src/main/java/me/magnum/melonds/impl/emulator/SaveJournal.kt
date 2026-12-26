package me.magnum.melonds.impl.emulator

import java.security.MessageDigest

/** The whole save of a write in progress, and what tells the file it was to replace. */
class SaveJournal(val data: ByteArray, private val oldHash: ByteArray) {

    enum class FileState {
        /** The write ended, only the journal was left behind */
        WRITTEN,
        /** Empty or cut */
        TORN,
        /** Still the save from before the write, or any save when that one couldn't be read then */
        OLD,
        /** Parts are missing in the middle, as after a power cut; an older save of the game with unused parts can look the same */
        PATCHY,
        /** Somebody put another save there since */
        REPLACED,
    }

    /** What [file], the save's content now, is after a write that may not have ended. */
    fun compare(file: ByteArray): FileState = when {
        file.contentEquals(data) -> FileState.WRITTEN
        file.size < data.size && file.indices.all { file[it] == data[it] } -> FileState.TORN
        oldHash.contentEquals(UNKNOWN_HASH) || hash(file).contentEquals(oldHash) -> FileState.OLD
        file.size <= data.size && file.indices.step(SECTOR_BYTES).all { isWrittenOrZero(file, it) } -> FileState.PATCHY
        else -> FileState.REPLACED
    }

    private fun isWrittenOrZero(file: ByteArray, start: Int): Boolean {
        val sector = start until minOf(start + SECTOR_BYTES, file.size)
        return sector.all { file[it] == data[it] } || sector.all { file[it] == 0.toByte() }
    }

    fun toBytes(): ByteArray {
        val content = MAGIC + oldHash + data
        return content + hash(content)
    }

    companion object {
        private val MAGIC = "melonade save 1\n".toByteArray()
        private const val HASH_BYTES = 32
        private const val SECTOR_BYTES = 512
        private val UNKNOWN_HASH = ByteArray(HASH_BYTES)

        /** The journal for a write of [data] over [old], null when the old save can't be read. */
        fun create(data: ByteArray, old: ByteArray?): SaveJournal {
            return SaveJournal(data, old?.let { hash(it) } ?: UNKNOWN_HASH)
        }

        /** Null when [bytes] aren't a whole journal. */
        fun fromBytes(bytes: ByteArray): SaveJournal? {
            val dataStart = MAGIC.size + HASH_BYTES
            val dataEnd = bytes.size - HASH_BYTES
            if (dataEnd < dataStart || !bytes.copyOf(MAGIC.size).contentEquals(MAGIC)) {
                return null
            }
            if (!hash(bytes.copyOf(dataEnd)).contentEquals(bytes.copyOfRange(dataEnd, bytes.size))) {
                return null
            }
            return SaveJournal(bytes.copyOfRange(dataStart, dataEnd), bytes.copyOfRange(MAGIC.size, dataStart))
        }

        private fun hash(bytes: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(bytes)
    }
}
