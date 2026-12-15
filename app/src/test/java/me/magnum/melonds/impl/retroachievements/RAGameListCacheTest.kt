package me.magnum.melonds.impl.retroachievements

import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import me.magnum.rcheevosapi.RAWebApi
import me.magnum.rcheevosapi.RAWebApiKeyStore
import me.magnum.rcheevosapi.exception.RAWebApiException
import okhttp3.Interceptor
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Protocol
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/** An interceptor answers every request, so nothing here reaches a network. */
class RAGameListCacheTest {

    @get:Rule
    val temporaryFolder = TemporaryFolder()

    private val json = Json {
        ignoreUnknownKeys = true
        explicitNulls = false
    }
    // The file system stamps writes with the real time
    private val now = System.currentTimeMillis()
    private val requestedConsoles = mutableListOf<String>()
    private var responseCode = 200
    private val allTitles = listOf("Game of 18", "Game of 78", "Game of 5")

    private val file by lazy { File(temporaryFolder.root, "ra_game_list_v2.json") }
    private val oldFile by lazy { File(temporaryFolder.root, "ra_game_list.json") }

    private fun cache(): RAGameListCache {
        val client = OkHttpClient.Builder()
            .addInterceptor(Interceptor { chain ->
                val consoleId = chain.request().url.queryParameter("i")!!
                requestedConsoles += consoleId
                Response.Builder()
                    .request(chain.request())
                    .protocol(Protocol.HTTP_1_1)
                    .code(responseCode)
                    .message("Status $responseCode")
                    .body("""[{"ID": ${consoleId}1, "Title": "Game of $consoleId"}]""".toResponseBody("application/json".toMediaType()))
                    .build()
            })
            .build()
        val keyStore = object : RAWebApiKeyStore {
            override fun getApiKey() = "key"
            override fun storeApiKey(apiKey: String) {}
            override fun clearApiKey() {}
        }
        return RAGameListCache(RAWebApi(client, json, keyStore), json, file, oldFile, now = { now })
    }

    private fun getTitles(cache: RAGameListCache = cache()) = runBlocking { cache.getGames() }.getOrThrow().map { it.title }

    @Test
    fun aMissingListIsDownloadedOncePerConsoleAndKept() {
        assertEquals(allTitles, getTitles())
        assertEquals(listOf("18", "78", "5"), requestedConsoles)

        assertEquals(allTitles, getTitles())
        assertEquals(3, requestedConsoles.size)
    }

    @Test
    fun theListOfAnEarlierBuildIsDeleted() {
        oldFile.writeText("[]")

        getTitles()

        assertFalse(oldFile.exists())
    }

    @Test
    fun aListOlderThanTheMaxAgeIsDownloadedAgain() {
        getTitles()
        file.setLastModified(now - RAGameListCache.MAX_AGE.inWholeMilliseconds - 1)

        getTitles()

        assertEquals(6, requestedConsoles.size)
    }

    @Test
    fun anOldListIsStillUsedWhenTheDownloadFails() {
        getTitles()
        file.setLastModified(now - RAGameListCache.MAX_AGE.inWholeMilliseconds - 1)
        responseCode = 503

        assertEquals(allTitles, getTitles())
    }

    @Test
    fun noListAndAFailedDownloadIsAFailure() {
        responseCode = 401

        val result = runBlocking { cache().getGames() }

        assertTrue(result.exceptionOrNull() is RAWebApiException.InvalidKey)
        assertTrue(!file.exists())
    }

    @Test
    fun aBrokenFileIsDownloadedAgain() {
        file.writeText("not json")
        file.setLastModified(now)

        assertEquals(allTitles, getTitles())
        assertEquals(3, requestedConsoles.size)
    }
}
