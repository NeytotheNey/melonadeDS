package me.magnum.rcheevosapi

import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.Json
import me.magnum.rcheevosapi.model.RAUserAuth
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Protocol
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RAApiAwardTest {

    private val userAuthStore = object : RAUserAuthStore {
        override suspend fun storeUserAuth(userAuth: RAUserAuth.Authenticated) {}
        override suspend fun getUserAuth(): RAUserAuth = RAUserAuth.Authenticated("player", "token")
        override suspend fun clearUserAuth() {}
        override suspend fun clearUserToken() {}
    }

    private val signatureProvider = object : RASignatureProvider {
        override fun provideAchievementSignature(achievementId: Long, userAuth: RAUserAuth.Authenticated, forHardcoreMode: Boolean) = "signature"
        override fun provideLeaderboardSignature(leaderboardId: Long, score: Int, userAuth: RAUserAuth.Authenticated) = "signature"
    }

    // Every request gets this reply, with no network
    private fun api(code: Int, body: String): RAApi {
        val client = OkHttpClient.Builder()
            .addInterceptor { chain ->
                Response.Builder()
                    .request(chain.request())
                    .protocol(Protocol.HTTP_1_1)
                    .code(code)
                    .message("Status $code")
                    .body(body.toResponseBody("application/json".toMediaType()))
                    .build()
            }
            .build()
        return RAApi(client, Json { ignoreUnknownKeys = true }, userAuthStore, signatureProvider)
    }

    private fun reply(success: Boolean, error: String?): String {
        val errorField = error?.let { ""","Error":"$it"""" } ?: ""
        return """{"Success":$success$errorField,"AchievementsRemaining":3,"Score":10,"SoftcoreScore":0,"AchievementID":101}"""
    }

    @Test
    fun anAwardTheAccountAlreadyHasIsASuccess() = runBlocking {
        val result = api(200, reply(false, "User already has this achievement unlocked.")).awardAchievement(101, forHardcoreMode = false)

        assertTrue(result.isSuccess)
        assertFalse(result.getOrThrow().achievementAwarded)
    }

    @Test
    fun anAwardTheAccountAlreadyHasIsASuccessWithAFailedStatus() = runBlocking {
        val result = api(409, reply(false, "User already has this achievement unlocked.")).awardAchievement(101, forHardcoreMode = false)

        assertTrue(result.isSuccess)
    }

    @Test
    fun anotherErrorFailsWithTheServersReason() = runBlocking {
        val result = api(200, reply(false, "Achievement not found")).awardAchievement(101, forHardcoreMode = false)

        assertEquals("Achievement not found", result.exceptionOrNull()?.message)
    }

    @Test
    fun aFailedStatusWithoutTheServersReasonFails() = runBlocking {
        val result = api(503, "<html><body>503 Service Temporarily Unavailable</body></html>").awardAchievement(101, forHardcoreMode = false)

        assertEquals("Status 503", result.exceptionOrNull()?.message)
    }

    @Test
    fun anAwardIsASuccess() = runBlocking {
        val result = api(200, reply(true, null)).awardAchievement(101, forHardcoreMode = false)

        assertTrue(result.getOrThrow().achievementAwarded)
        assertEquals(3, result.getOrThrow().remainingAchievements)
    }
}
