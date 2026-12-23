package me.magnum.melonds.impl.libretro

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import okhttp3.Interceptor
import okhttp3.OkHttpClient
import okhttp3.Protocol
import okhttp3.Response
import okhttp3.ResponseBody.Companion.asResponseBody
import okio.Buffer
import okio.Source
import okio.Timeout
import okio.buffer
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class LibretroClientTest {

    @Test
    fun theDatsAreAtTheirPlaces() {
        val base = "https://raw.githubusercontent.com/libretro/libretro-database/master"

        assertEquals("$base/metadat/no-intro/Nintendo%20-%20Nintendo%20DS.dat", LibretroClient.datUrl(LibretroDatFile.NO_INTRO).toString())
        assertEquals("$base/dat/Nintendo%20-%20Nintendo%20DS.dat", LibretroClient.datUrl(LibretroDatFile.DETAILS).toString())
    }

    @Test
    fun aNamesUnsafeCharactersBecomeUnderscores() {
        val url = LibretroClient.imageUrl("a&b*c/d:e`f<g>h?i\\j|k\"l", LibretroArtKind.BOX_ART)

        assertEquals("a_b_c_d_e_f_g_h_i_j_k_l.png", url.pathSegments.last())
    }

    @Test
    fun theRestOfTheNameIsPercentEncoded() {
        val url = LibretroClient.imageUrl("100% Pokémon #1 + 2 (USA)", LibretroArtKind.TITLE)

        assertEquals(
            "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_DS/master/Named_Titles/100%25%20Pok%C3%A9mon%20%231%20+%202%20(USA).png",
            url.toString(),
        )
    }

    @Test
    fun aNameCannotLeaveTheFolder() {
        val url = LibretroClient.imageUrl("../../..", LibretroArtKind.BOX_ART)

        assertEquals(listOf("libretro-thumbnails", "Nintendo_-_Nintendo_DS", "master", "Named_Boxarts", ".._.._...png"), url.pathSegments)
    }

    @Test
    fun cancellingStopsADownloadWhoseBodyIsStillComingIn() {
        val hasBodyStarted = CountDownLatch(1)
        val isCallCancelled = CountDownLatch(1)
        // Its body never comes, as on a stalled connection, and only a cancelled call ends the read
        val stalled = Interceptor { chain ->
            val source = object : Source {
                override fun read(sink: Buffer, byteCount: Long): Long {
                    hasBodyStarted.countDown()
                    val giveUpAt = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
                    while (!chain.call().isCanceled()) {
                        check(System.nanoTime() < giveUpAt) { "Never cancelled" }
                        Thread.sleep(5)
                    }
                    isCallCancelled.countDown()
                    throw IOException("Canceled")
                }

                override fun timeout() = Timeout.NONE
                override fun close() = Unit
            }
            Response.Builder().request(chain.request()).protocol(Protocol.HTTP_1_1).code(200).message("OK").body(source.buffer().asResponseBody(null, -1)).build()
        }
        val client = LibretroClient(OkHttpClient.Builder().addInterceptor(stalled).build())
        var result: LibretroImageResult? = null

        runBlocking {
            val download = launch(Dispatchers.IO) { result = client.downloadImage("A", LibretroArtKind.BOX_ART) }
            assertTrue(hasBodyStarted.await(10, TimeUnit.SECONDS))
            download.cancelAndJoin()
            assertTrue(download.isCancelled)
        }

        assertEquals(0L, isCallCancelled.count)
        // Not a failure of the host, which would count against the run
        assertNull(result)
    }

    @Test
    fun aLinkIsOnlyThePlainNameOfAnImage() {
        assertEquals("Up (USA) (En,Fr).png", LibretroClient.linkedFileName("Up (USA) (En,Fr).png".toByteArray()))
        listOf("../secret.png", "a\\b.png", "a\nb.png", "404: Not Found", "", "a".repeat(2000) + ".png").forEach {
            assertNull(it, LibretroClient.linkedFileName(it.toByteArray()))
        }
        assertNull(LibretroClient.linkedFileName(byteArrayOf(0x89.toByte(), 0x50, 0x4E, 0x47)))
    }
}
