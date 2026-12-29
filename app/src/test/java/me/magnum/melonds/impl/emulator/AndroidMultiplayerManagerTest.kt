package me.magnum.melonds.impl.emulator

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class AndroidMultiplayerManagerTest {

    @Test
    fun wifiComesBeforeACableAndAHotspot() {
        assertEquals("10.0.0.2", pickLocalAddress(listOf("ap0" to "10.0.0.4", "eth0" to "10.0.0.3", "wlan0" to "10.0.0.2")))
        assertEquals("10.0.0.3", pickLocalAddress(listOf("ap0" to "10.0.0.4", "eth0" to "10.0.0.3")))
    }

    @Test
    fun aMobileNetworkOrVpnIsNoLocalAddress() {
        assertNull(pickLocalAddress(listOf("lo" to "127.0.0.1", "rmnet_data0" to "10.0.0.5", "tun0" to "10.0.0.6")))
    }
}
