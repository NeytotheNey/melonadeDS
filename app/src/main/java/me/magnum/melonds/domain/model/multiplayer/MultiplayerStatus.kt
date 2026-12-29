package me.magnum.melonds.domain.model.multiplayer

/** The multiplayer session of the running DS game, in the order of LanState in LanSession.h; [LOST] is a session that its host ended or that broke. */
enum class MultiplayerStatus {
    IDLE,
    DISCOVERING,
    CONNECTING,
    HOSTING,
    JOINED,
    LOST,
}
