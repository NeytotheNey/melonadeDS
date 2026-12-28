package me.magnum.melonds.domain.model.multiplayer

/** A game that another device on the network hosts. */
data class MultiplayerGame(val address: String, val name: String, val playerCount: Int, val maxPlayers: Int) {
    /** For MultiplayerJNI.cpp, as in [MultiplayerPlayer]. */
    constructor(address: ByteArray, name: ByteArray, playerCount: Int, maxPlayers: Int) : this(String(address), String(name), playerCount, maxPlayers)
}
