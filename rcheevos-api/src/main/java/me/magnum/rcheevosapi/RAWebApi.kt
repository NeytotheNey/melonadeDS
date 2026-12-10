package me.magnum.rcheevosapi

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import me.magnum.rcheevosapi.dto.GameDetailsDto
import me.magnum.rcheevosapi.dto.GameListEntryDto
import me.magnum.rcheevosapi.exception.RAWebApiException
import me.magnum.rcheevosapi.model.RAGameDetails
import me.magnum.rcheevosapi.model.RAGameId
import me.magnum.rcheevosapi.model.RAGameListEntry
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import java.io.ByteArrayOutputStream
import java.io.IOException
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

/** The Web API carries the user's key in the URL, so never log [Request]s, [Response]s or [Call]s or add a logging interceptor. */
class RAWebApi(
    okHttpClient: OkHttpClient,
    private val json: Json,
    private val keyStore: RAWebApiKeyStore,
) {

    companion object {
        private const val API_HOST = "retroachievements.org"
        private const val MEDIA_HOST = "media.retroachievements.org"

        private const val PARAMETER_API_KEY = "y"
        private const val PARAMETER_GAME_ID = "i"

        private const val TITLE_FIELD = "Title"

        private const val MAX_IMAGE_BYTES = 16 * 1024 * 1024
        // A console's whole list is well under a megabyte, so this only stops a runaway response
        private const val MAX_GAME_LIST_BYTES = 16 * 1024 * 1024
        private const val MAX_GAMES_PER_LIST = 100_000

        // A game that exists, so being told it doesn't means the answer can't be trusted
        private val CONTROL_GAME_ID = RAGameId(1)

        // What RetroAchievements returns for a game with no icon or no other image
        private val PLACEHOLDER_IMAGES = setOf("/Images/000001.png", "/Images/000002.png")
        private val IMAGE_PATH = Regex("/Images/([A-Za-z0-9_-]+\\.(?:png|jpe?g|gif|webp))", RegexOption.IGNORE_CASE)

        /** The media host URL for [imagePath], or null unless the API gave a plain image name. */
        fun imageUrl(imagePath: String): HttpUrl? {
            val imageName = IMAGE_PATH.matchEntire(imagePath)?.groupValues?.get(1) ?: return null
            return HttpUrl.Builder()
                .scheme("https")
                .host(MEDIA_HOST)
                .addPathSegment("Images")
                .addPathSegment(imageName)
                .build()
        }
    }

    // Following a redirect could take the key or an image request to another host
    private val client = okHttpClient.newBuilder()
        .followRedirects(false)
        .followSslRedirects(false)
        .build()

    /** Calls `API_GetGame` with the stored key; null when RetroAchievements doesn't know the game (a 200 with nothing in it). */
    suspend fun getGame(gameId: RAGameId): Result<RAGameDetails?> {
        val apiKey = keyStore.getApiKey() ?: return Result.failure(RAWebApiException.MissingKey())
        return getGame(gameId, apiKey)
    }

    /** Asks for a game that exists, to tell whether "not found" answers can be believed. */
    suspend fun getControlGame(): Result<RAGameDetails?> = getGame(CONTROL_GAME_ID)

    /** Tries [apiKey] with one `API_GetGame` call, failing with [RAWebApiException.InvalidKey] if it is rejected. */
    suspend fun testApiKey(apiKey: String): Result<Unit> {
        return getGame(CONTROL_GAME_ID, apiKey).mapCatching { game ->
            if (game == null) {
                throw RAWebApiException.UnexpectedResponse()
            }
        }
    }

    /** Calls `API_GetGameList` for every game of [consoleId], with or without achievements; entries with no id or title are left out. */
    suspend fun getGameList(consoleId: Int): Result<List<RAGameListEntry>> {
        val apiKey = keyStore.getApiKey() ?: return Result.failure(RAWebApiException.MissingKey())
        val url = HttpUrl.Builder()
            .scheme("https")
            .host(API_HOST)
            .addPathSegment("API")
            .addPathSegment("API_GetGameList.php")
            .addQueryParameter(PARAMETER_GAME_ID, consoleId.toString())
            .addQueryParameter(PARAMETER_API_KEY, apiKey)
            .build()

        return request(Request.Builder().get().url(url).build()) { response ->
            when (response.code) {
                200 -> parseGameList(consoleId, readLimited(response, MAX_GAME_LIST_BYTES) { RAWebApiException.UnexpectedResponse() }.decodeToString())
                401, 403 -> throw RAWebApiException.InvalidKey()
                429 -> throw RAWebApiException.RateLimited()
                else -> throw RAWebApiException.HttpError(response.code)
            }
        }
    }

    /** Downloads an image from the media host, where [imagePath] is the value of one of the API's image fields. */
    suspend fun downloadImage(imagePath: String): Result<ByteArray> {
        val url = imageUrl(imagePath) ?: return Result.failure(RAWebApiException.InvalidImagePath())
        return request(Request.Builder().get().url(url).build()) { response ->
            if (response.code != 200) {
                throw RAWebApiException.HttpError(response.code)
            }
            // A page instead of an image says something about the host, as a block or a challenge page would, and nothing about the image
            if (response.body.contentType()?.type == "text") {
                throw RAWebApiException.UnexpectedResponse()
            }
            readLimited(response, MAX_IMAGE_BYTES) { RAWebApiException.ImageTooLarge() }
        }
    }

    private suspend fun getGame(gameId: RAGameId, apiKey: String): Result<RAGameDetails?> {
        val url = HttpUrl.Builder()
            .scheme("https")
            .host(API_HOST)
            .addPathSegment("API")
            .addPathSegment("API_GetGame.php")
            .addQueryParameter(PARAMETER_GAME_ID, gameId.id.toString())
            .addQueryParameter(PARAMETER_API_KEY, apiKey)
            .build()

        return request(Request.Builder().get().url(url).build()) { response ->
            when (response.code) {
                200 -> parseGame(gameId, response.body.string())
                401, 403 -> throw RAWebApiException.InvalidKey()
                429 -> throw RAWebApiException.RateLimited()
                else -> throw RAWebApiException.HttpError(response.code)
            }
        }
    }

    private suspend fun <T> request(request: Request, handleResponse: (Response) -> T): Result<T> = withContext(Dispatchers.IO) {
        try {
            Result.success(execute(request).use(handleResponse))
        } catch (e: CancellationException) {
            throw e
        } catch (e: RAWebApiException) {
            Result.failure(e)
        } catch (e: Exception) {
            // Only the type, since OkHttp's messages aren't ours to promise anything about
            Result.failure(RAWebApiException.NetworkError(e.javaClass.simpleName))
        }
    }

    private suspend fun execute(request: Request): Response = suspendCancellableCoroutine { continuation ->
        val call = client.newCall(request)
        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                continuation.resumeWithException(RAWebApiException.NetworkError(e.javaClass.simpleName))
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

    private fun parseGame(gameId: RAGameId, body: String): RAGameDetails? {
        val element = try {
            json.parseToJsonElement(body)
        } catch (_: SerializationException) {
            throw RAWebApiException.UnexpectedResponse()
        }
        // Only an empty answer means an unknown game, and garbage the parser lets through mustn't pass for it because that is never retried
        if ((element is JsonArray && element.isEmpty()) || (element is JsonObject && element.isEmpty())) {
            return null
        }
        // An object about something else, such as an error message, isn't an answer about the game; one with an empty title is
        if (element !is JsonObject || TITLE_FIELD !in element) {
            throw RAWebApiException.UnexpectedResponse()
        }

        val dto = try {
            json.decodeFromJsonElement(GameDetailsDto.serializer(), element)
        } catch (_: SerializationException) {
            throw RAWebApiException.MalformedResponse()
        }
        val title = dto.title.orNullIfBlank() ?: return null

        return RAGameDetails(
            id = gameId,
            title = title,
            publisher = dto.publisher.orNullIfBlank(),
            developer = dto.developer.orNullIfBlank(),
            genre = dto.genre.orNullIfBlank(),
            released = dto.released.orNullIfBlank(),
            releasedGranularity = dto.releasedGranularity.orNullIfBlank(),
            imageIcon = dto.imageIcon.toImagePath(),
            imageTitle = dto.imageTitle.toImagePath(),
            imageIngame = dto.imageIngame.toImagePath(),
            imageBoxArt = dto.imageBoxArt.toImagePath(),
        )
    }

    private fun parseGameList(consoleId: Int, body: String): List<RAGameListEntry> {
        val element = try {
            json.parseToJsonElement(body)
        } catch (_: SerializationException) {
            throw RAWebApiException.UnexpectedResponse()
        }
        if (element !is JsonArray || element.size > MAX_GAMES_PER_LIST) {
            throw RAWebApiException.UnexpectedResponse()
        }

        return element.mapNotNull { entry ->
            val dto = try {
                json.decodeFromJsonElement(GameListEntryDto.serializer(), entry)
            } catch (_: SerializationException) {
                return@mapNotNull null
            }
            val title = dto.title.orNullIfBlank() ?: return@mapNotNull null
            val gameId = dto.id?.takeIf { it > 0 } ?: return@mapNotNull null
            RAGameListEntry(gameId = gameId, title = title, consoleId = consoleId, imageIcon = dto.imageIcon.toImagePath())
        }
    }

    private fun readLimited(response: Response, maxBytes: Int, tooLarge: () -> RAWebApiException): ByteArray {
        val output = ByteArrayOutputStream()
        val buffer = ByteArray(16 * 1024)
        response.body.byteStream().use { input ->
            while (true) {
                val read = input.read(buffer)
                if (read < 0) {
                    return output.toByteArray()
                }
                output.write(buffer, 0, read)
                if (output.size() > maxBytes) {
                    throw tooLarge()
                }
            }
        }
    }

    private fun String?.orNullIfBlank(): String? = this?.trim()?.takeIf { it.isNotEmpty() }

    private fun String?.toImagePath(): String? = orNullIfBlank()?.takeIf { it !in PLACEHOLDER_IMAGES }
}
