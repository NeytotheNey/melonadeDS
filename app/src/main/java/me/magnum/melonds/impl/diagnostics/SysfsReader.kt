package me.magnum.melonds.impl.diagnostics

import androidx.annotation.VisibleForTesting
import java.io.FileInputStream

/** Reads small /proc and /sys files into one reused buffer, so a sample allocates nothing; use each instance from one thread. */
internal class SysfsReader {

    companion object {
        /** utime + stime in clock ticks of a /proc stat line, or -1; fields count from the last ')' since the name may hold parentheses. */
        @VisibleForTesting
        fun parseStatCpuTicks(buffer: ByteArray, length: Int): Long {
            val fields = LongArray(2)
            return if (parseStatFields(buffer, length, fields, needsStartTime = false)) fields[0] else -1L
        }

        /** Fills [out] with utime + stime and, if [needsStartTime], the start time since boot; false if unparsable. */
        fun parseStatFields(buffer: ByteArray, length: Int, out: LongArray, needsStartTime: Boolean = true): Boolean {
            var close = -1
            for (i in length - 1 downTo 0) {
                if (buffer[i] == ')'.code.toByte()) {
                    close = i
                    break
                }
            }
            if (close < 0) {
                return false
            }

            // Field 3 (state) is the first one after ") "; utime and stime are fields 14 and 15, starttime is 22
            var position = close + 1
            var field = 2
            var utime = -1L
            while (position < length) {
                while (position < length && isSeparator(buffer[position])) position++
                if (position >= length) break
                val start = position
                while (position < length && !isSeparator(buffer[position])) position++
                field++
                if (field == 14) {
                    utime = parseLong(buffer, start, position)
                } else if (field == 15) {
                    val stime = parseLong(buffer, start, position)
                    if (utime < 0 || stime < 0) return false
                    out[0] = utime + stime
                    if (!needsStartTime) return true
                } else if (field == 22) {
                    out[1] = parseLong(buffer, start, position)
                    return out[1] >= 0
                }
            }
            return false
        }

        /** The name between the first '(' and the last ')' of a /proc stat line, as packed [start, end) offsets, or -1. */
        fun findStatName(buffer: ByteArray, length: Int): Long {
            var open = -1
            for (i in 0 until length) {
                if (buffer[i] == '('.code.toByte()) {
                    open = i
                    break
                }
            }
            var close = -1
            for (i in length - 1 downTo 0) {
                if (buffer[i] == ')'.code.toByte()) {
                    close = i
                    break
                }
            }
            if (open < 0 || close <= open) {
                return -1L
            }
            return ((open + 1).toLong() shl 32) or close.toLong()
        }

        /** The number after "[key]:" at the start of a line of a /proc status file (kB for the Vm* lines), or -1. */
        @VisibleForTesting
        fun parseStatusValue(buffer: ByteArray, length: Int, key: String): Long {
            var lineStart = 0
            while (lineStart < length) {
                if (matchesAt(buffer, length, lineStart, key) && lineStart + key.length < length && buffer[lineStart + key.length] == ':'.code.toByte()) {
                    var position = lineStart + key.length + 1
                    while (position < length && isSeparator(buffer[position])) position++
                    return parseLong(buffer, position, length)
                }
                while (lineStart < length && buffer[lineStart] != '\n'.code.toByte()) lineStart++
                lineStart++
            }
            return -1L
        }

        private fun matchesAt(buffer: ByteArray, length: Int, start: Int, text: String): Boolean {
            if (start + text.length > length) return false
            for (i in text.indices) {
                if (buffer[start + i] != text[i].code.toByte()) return false
            }
            return true
        }

        fun isSeparator(byte: Byte): Boolean {
            return byte == ' '.code.toByte() || byte == '\n'.code.toByte() || byte == '\t'.code.toByte()
        }

        /** The non-negative decimal number in [start, end), or -1 if it doesn't start with a digit. */
        fun parseLong(buffer: ByteArray, start: Int, end: Int): Long {
            var value = 0L
            var digits = 0
            var i = start
            while (i < end) {
                val digit = buffer[i] - '0'.code.toByte()
                if (digit !in 0..9) break
                value = value * 10 + digit
                digits++
                i++
            }
            return if (digits > 0) value else -1L
        }

        /** Splits the whitespace-separated numbers in [buffer] into [out]; returns how many were read. */
        fun parseLongs(buffer: ByteArray, length: Int, out: LongArray): Int {
            var count = 0
            var position = 0
            while (position < length && count < out.size) {
                while (position < length && (isSeparator(buffer[position]) || buffer[position] == ','.code.toByte())) position++
                if (position >= length) break
                val start = position
                while (position < length && !isSeparator(buffer[position]) && buffer[position] != ','.code.toByte()) position++
                val value = parseLong(buffer, start, position)
                if (value < 0) break
                out[count++] = value
            }
            return count
        }
    }

    val buffer = ByteArray(4096)

    /** This process's utime + stime in clock ticks, or -1. */
    fun readProcessCpuTicks(): Long {
        val length = readFile("/proc/self/stat")
        return if (length > 0) parseStatCpuTicks(buffer, length) else -1L
    }

    /** This process's resident memory (VmRSS) in kB, or -1. */
    fun readResidentSetKb(): Long {
        val length = readFile("/proc/self/status")
        return if (length > 0) parseStatusValue(buffer, length, "VmRSS") else -1L
    }

    fun readFirstNumber(path: String): Long? {
        val length = readFile(path)
        if (length <= 0) return null
        var start = 0
        while (start < length && isSeparator(buffer[start])) start++
        return parseLong(buffer, start, length).takeIf { it >= 0 }
    }

    fun readText(path: String): String? {
        val length = readFile(path)
        return if (length > 0) String(buffer, 0, length, Charsets.US_ASCII) else null
    }

    /** Reads [path] into [buffer]; returns the byte count, or -1 if missing or denied by SELinux. */
    fun readFile(path: String): Int {
        return try {
            FileInputStream(path).use { stream ->
                var total = 0
                while (total < buffer.size) {
                    val read = stream.read(buffer, total, buffer.size - total)
                    if (read <= 0) break
                    total += read
                }
                total
            }
        } catch (e: Exception) {
            // Missing or denied files are expected: the caller treats -1 as "not readable here"
            -1
        }
    }
}
