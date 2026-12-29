package me.magnum.melonds.impl.emulator

import android.Manifest
import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.Build
import androidx.core.content.getSystemService
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import me.magnum.melonds.MelonEmulator
import me.magnum.melonds.common.PermissionHandler
import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus
import me.magnum.melonds.domain.services.MultiplayerManager
import me.magnum.melonds.impl.diagnostics.DebugLog
import java.net.Inet4Address
import java.net.NetworkInterface
import java.net.SocketException

/** Off the main thread, as the native calls wait for a frame presentation, for the emulator thread or for the network. */
class AndroidMultiplayerManager(private val context: Context, private val permissionHandler: PermissionHandler) : MultiplayerManager {

    override suspend fun isPlayingWithOthers(): Boolean = withContext(Dispatchers.IO) { MelonEmulator.isPlayingWithOthers() }

    override suspend fun requestNetworkAccess(): Boolean {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.CINNAMON_BUN || permissionHandler.checkPermission(Manifest.permission.ACCESS_LOCAL_NETWORK)
    }

    override suspend fun getStatus(): MultiplayerStatus = withContext(Dispatchers.IO) {
        MultiplayerStatus.entries[MelonEmulator.getMultiplayerStatus()]
    }

    override suspend fun getPlayers(): List<MultiplayerPlayer> = withContext(Dispatchers.IO) { MelonEmulator.getMultiplayerPlayers().asList() }

    override suspend fun getGames(): List<MultiplayerGame> = withContext(Dispatchers.IO) { MelonEmulator.getMultiplayerGames().asList() }

    override suspend fun host(playerName: String, maxPlayers: Int): Boolean = withContext(Dispatchers.IO) {
        MelonEmulator.hostMultiplayer(playerName.toByteArray(), maxPlayers).also { DebugLog.event { "Multiplayer hosted (success=$it)" } }
    }

    override suspend fun join(playerName: String, address: String): Boolean = withContext(Dispatchers.IO) {
        MelonEmulator.joinMultiplayer(playerName.toByteArray(), address.toByteArray()).also { DebugLog.event { "Multiplayer joined (success=$it)" } }
    }

    override suspend fun leave() = withContext(Dispatchers.IO) { MelonEmulator.leaveMultiplayer() }

    override suspend fun startDiscovery(): Boolean = withContext(Dispatchers.IO) { MelonEmulator.startMultiplayerDiscovery() }

    override suspend fun stopDiscovery() = withContext(Dispatchers.IO) { MelonEmulator.stopMultiplayerDiscovery() }

    override suspend fun getLocalAddress(): String? = withContext(Dispatchers.IO) {
        try {
            val addresses = NetworkInterface.getNetworkInterfaces()?.toList().orEmpty().flatMap { network ->
                network.inetAddresses.toList().filterIsInstance<Inet4Address>().mapNotNull { address -> address.hostAddress?.let { network.name to it } }
            }
            pickLocalAddress(addresses)
        } catch (e: SocketException) {
            DebugLog.warn(DebugLog.TAG, "Could not read this device's addresses", e)
            null
        }
    }

    override suspend fun isVpnOn(): Boolean = withContext(Dispatchers.IO) {
        val connectivityManager = context.getSystemService<ConnectivityManager>()
        connectivityManager?.getNetworkCapabilities(connectivityManager.activeNetwork)?.hasTransport(NetworkCapabilities.TRANSPORT_VPN) == true
    }
}

// Wi-Fi, a cable, then this device's own hotspot; a mobile network or a VPN also has private addresses, but nobody nearby reaches them
private val LOCAL_INTERFACES = listOf("wlan", "eth", "swlan", "ap")

/** The address other devices can reach, out of interface name and address pairs; one per network, as a phone can be on Wi-Fi and have a hotspot. */
internal fun pickLocalAddress(addresses: List<Pair<String, String>>): String? {
    val local = LOCAL_INTERFACES.flatMap { prefix -> addresses.filter { (name, _) -> name.startsWith(prefix) } }
    return local.joinToString { (_, address) -> address }.ifEmpty { null }
}
