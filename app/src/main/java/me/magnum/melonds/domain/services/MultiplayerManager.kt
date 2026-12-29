package me.magnum.melonds.domain.services

import me.magnum.melonds.domain.model.multiplayer.MultiplayerGame
import me.magnum.melonds.domain.model.multiplayer.MultiplayerPlayer
import me.magnum.melonds.domain.model.multiplayer.MultiplayerStatus

/** Multiplayer over the local network for the running DS game; without one every call does nothing and answers as if idle. */
interface MultiplayerManager {

    /** Whether a session is on or connecting, or the DS plays online; fast-forward, rewind and state loads are off then. */
    suspend fun isPlayingWithOthers(): Boolean

    /** Asks for access to the local network where Android wants that; false when the player denied it. */
    suspend fun requestNetworkAccess(): Boolean

    suspend fun getStatus(): MultiplayerStatus

    suspend fun getPlayers(): List<MultiplayerPlayer>

    /** The games found since [startDiscovery]. */
    suspend fun getGames(): List<MultiplayerGame>

    suspend fun host(playerName: String, maxPlayers: Int): Boolean

    /** Takes up to 5 seconds when nobody answers; [leave] makes it fail. */
    suspend fun join(playerName: String, address: String): Boolean

    /** Ends the session, or a join or discovery on its way. */
    suspend fun leave()

    suspend fun startDiscovery(): Boolean

    /** Ends the discovery only, not a session. */
    suspend fun stopDiscovery()

    /** This device's IPv4 address on the local network, null without one. */
    suspend fun getLocalAddress(): String?

    /** Whether a VPN takes this app's traffic, which often keeps it off the local network. */
    suspend fun isVpnOn(): Boolean
}
