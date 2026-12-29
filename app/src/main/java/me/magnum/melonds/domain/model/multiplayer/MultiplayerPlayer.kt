package me.magnum.melonds.domain.model.multiplayer

/** A player in the multiplayer session; one that [isConnecting] isn't in it yet. */
data class MultiplayerPlayer(val name: String, val isHost: Boolean, val isLocal: Boolean, val isConnecting: Boolean, val pingMs: Int) {
    /** For MultiplayerJNI.cpp: a name from the network can be broken UTF-8, which only Kotlin decodes safely. */
    constructor(name: ByteArray, isHost: Boolean, isLocal: Boolean, isConnecting: Boolean, pingMs: Int) : this(String(name), isHost, isLocal, isConnecting, pingMs)
}
