package me.magnum.melonds.impl.libretro

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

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
    fun aLinkIsOnlyThePlainNameOfAnImage() {
        assertEquals("Up (USA) (En,Fr).png", LibretroClient.linkedFileName("Up (USA) (En,Fr).png".toByteArray()))
        listOf("../secret.png", "a\\b.png", "a\nb.png", "404: Not Found", "", "a".repeat(2000) + ".png").forEach {
            assertNull(it, LibretroClient.linkedFileName(it.toByteArray()))
        }
        assertNull(LibretroClient.linkedFileName(byteArrayOf(0x89.toByte(), 0x50, 0x4E, 0x47)))
    }
}
