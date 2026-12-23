package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import me.magnum.melonds.impl.diagnostics.DebugLog
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.OutputStream
import java.util.concurrent.TimeUnit
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

/** The libretro-database files in use: No-Intro names every dump, and GameTDB has the details. */
enum class LibretroDatFile(val path: String, val cacheName: String) {
    NO_INTRO("metadat/no-intro", "no-intro.dat"),
    DETAILS("dat", "details.dat"),
}

sealed interface LibretroImageResult {
    class Image(val bytes: ByteArray) : LibretroImageResult
    data object NotFound : LibretroImageResult
    data object RateLimited : LibretroImageResult
    data object Failed : LibretroImageResult
}

/** Downloads libretro's DATs and thumbnails from their GitHub repositories, with no account and nothing about the user. */
class LibretroClient(okHttpClient: OkHttpClient) {

    companion object {
        private const val HOST = "raw.githubusercontent.com"
        private const val DATABASE_PATH = "libretro/libretro-database/master"
        // thumbnails.libretro.com answers 404 for the DS
        private const val THUMBNAILS_PATH = "libretro-thumbnails/Nintendo_-_Nintendo_DS/master"
        private const val DAT_NAME = "Nintendo - Nintendo DS.dat"

        private const val TIMEOUT_MINUTES = 5L
        private const val MAX_DAT_BYTES = 32 * 1024 * 1024
        private const val MAX_IMAGE_BYTES = 16 * 1024 * 1024
        private const val MAX_LINK_BYTES = 1024
        private const val MAX_LINKS = 2
        private const val IMAGE_EXTENSION = ".png"
        private val UNSAFE_CHARACTERS = Regex("[&*/:`<>?\\\\|\"]")

        fun datUrl(dat: LibretroDatFile): HttpUrl = url(DATABASE_PATH).addPathSegments(dat.path).addPathSegment(DAT_NAME).build()

        /** The image of the game with this No-Intro [name], written as libretro's thumbnail names are. */
        fun imageUrl(name: String, kind: LibretroArtKind): HttpUrl = fileUrl(name.replace(UNSAFE_CHARACTERS, "_") + IMAGE_EXTENSION, kind)

        private fun fileUrl(fileName: String, kind: LibretroArtKind): HttpUrl = url(THUMBNAILS_PATH).addPathSegment(kind.folder).addPathSegment(fileName).build()

        private fun url(path: String) = HttpUrl.Builder().scheme("https").host(HOST).addPathSegments(path)

        /** The file name that a link in the repository holds, or null if [bytes] are anything else; GitHub sends a link's text instead of the image. */
        fun linkedFileName(bytes: ByteArray): String? {
            if (bytes.size > MAX_LINK_BYTES) return null
            val name = bytes.decodeToString()
            return name.takeIf { it.endsWith(IMAGE_EXTENSION) && it.none { char -> char == '/' || char == '\\' || char == '\uFFFD' || char.isISOControl() } }
        }
    }

    private class HttpException(val code: Int) : IOException("HTTP $code")
    private class TooLargeException : IOException("The file is too large")

    // A redirect would lead to another host, and none is expected
    private val client = okHttpClient.newBuilder()
        .followRedirects(false)
        .followSslRedirects(false)
        .callTimeout(TIMEOUT_MINUTES, TimeUnit.MINUTES)
        .build()

    /** Downloads [dat] into [file] and returns whether all of it came. */
    suspend fun downloadDat(dat: LibretroDatFile, file: File): Boolean = withContext(Dispatchers.IO) {
        try {
            file.outputStream().use { download(datUrl(dat), it, MAX_DAT_BYTES) }
            true
        } catch (e: IOException) {
            DebugLog.warn(DebugLog.TAG, "Could not download libretro's ${dat.cacheName}", e)
            false
        }
    }

    suspend fun downloadImage(name: String, kind: LibretroArtKind): LibretroImageResult = withContext(Dispatchers.IO) {
        try {
            var bytes = downloadBytes(imageUrl(name, kind))
            var links = 0
            while (links < MAX_LINKS) {
                val target = linkedFileName(bytes) ?: break
                bytes = downloadBytes(fileUrl(target, kind))
                links++
            }
            LibretroImageResult.Image(bytes)
        } catch (e: HttpException) {
            when (e.code) {
                404, 410 -> LibretroImageResult.NotFound
                429 -> LibretroImageResult.RateLimited
                else -> LibretroImageResult.Failed
            }
        } catch (e: IOException) {
            DebugLog.warn(DebugLog.TAG, "Could not download a libretro image", e)
            LibretroImageResult.Failed
        }
    }

    private suspend fun downloadBytes(url: HttpUrl): ByteArray {
        return ByteArrayOutputStream().also { download(url, it, MAX_IMAGE_BYTES) }.toByteArray()
    }

    private suspend fun download(url: HttpUrl, output: OutputStream, maxBytes: Int) {
        val context = currentCoroutineContext()
        execute(Request.Builder().get().url(url).build()).use { response ->
            if (response.code != 200) {
                throw HttpException(response.code)
            }
            val input = response.body?.byteStream() ?: throw IOException("No response body")
            val buffer = ByteArray(16 * 1024)
            var total = 0
            while (true) {
                context.ensureActive()
                val read = input.read(buffer)
                if (read < 0) {
                    return
                }
                total += read
                if (total > maxBytes) {
                    throw TooLargeException()
                }
                output.write(buffer, 0, read)
            }
        }
    }

    private suspend fun execute(request: Request): Response = suspendCancellableCoroutine { continuation ->
        val call = client.newCall(request)
        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                continuation.resumeWithException(e)
            }

            override fun onResponse(call: Call, response: Response) {
                // If the coroutine was cancelled in the meantime nobody will read this response, and it would leak a connection
                continuation.resume(response) { _, _, _ -> response.close() }
            }
        })

        continuation.invokeOnCancellation {
            call.cancel()
        }
    }
}
