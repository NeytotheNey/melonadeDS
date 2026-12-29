package me.magnum.melonds.impl.emulator

/** Event types the emulator emits; they must match AndroidMelonEventMessenger.h. */
enum class EmulatorEventType(val event: Int) {
    /** Rumble start, with the duration in ms (`i32`). */
    EventRumbleStart(100),
    EventRumbleStop(101),
    EventEmulatorStop(102),

    /** Vulkan failed: whether it had been drawing (`i32`), then whether OpenGL took over and not software (`i32`). */
    EventVulkanFailed(103),

    /** A load, a rewind, a reset or an exit waits for the game to finish its save; no data. */
    EventSaveFinishing(104),

    /** A multiplayer session, join or discovery started or ended (`i32`, 0 or 1). */
    EventMultiplayerSessionChanged(105),

    /** Multiplayer or online play started or ended (`i32`, 0 or 1). */
    EventPlayingWithOthersChanged(106),

    /** RA achievement primed, with the achievement ID (`i64`). */
    EventRAAchievementPrimed(200),

    /** RA achievement triggered, with the achievement ID (`i64`). */
    EventRAAchievementTriggered(201),

    /** RA achievement unprimed, with the achievement ID (`i64`). */
    EventRAAchievementUnprimed(202),

    /** The payload of EventRAAchievementProgressUpdated is in docs/code-notes.md. */
    EventRAAchievementProgressUpdated(203),

    /** RA leaderboard attempt started, with the leaderboard ID (`i64`). */
    EventRALeaderboardAttemptStarted(210),

    /** The payload of EventRALeaderboardAttemptUpdated is in docs/code-notes.md. */
    EventRALeaderboardAttemptUpdated(211),

    /** RA leaderboard attempt canceled, with the leaderboard ID (`i64`). */
    EventRALeaderboardAttemptCanceled(212),

    /** The payload of EventRALeaderboardAttemptCompleted is in docs/code-notes.md. */
    EventRALeaderboardAttemptCompleted(213),

    /** The payload of EventLuaScriptStopped is in docs/code-notes.md. */
    EventLuaScriptStopped(300),

    /** The payload of EventLuaSwapScreens is in docs/code-notes.md. */
    EventLuaSwapScreens(301),

    /** The payload of EventLuaShowControls is in docs/code-notes.md. */
    EventLuaShowControls(302),

    /** The payload of EventLuaFastForward is in docs/code-notes.md. */
    EventLuaFastForward(303),

    /** Lua storage snapshots are waiting to be saved (see MelonEmulator.drainLuaData); no data. */
    EventLuaDataSaved(304),

    /** The payload of EventLuaSetLayout is in docs/code-notes.md. */
    EventLuaSetLayout(305),

    /** A Lua script loaded one of its savestates; no data. */
    EventLuaStateLoaded(306),

    /** The payload of EventLuaTiltShift is in docs/code-notes.md. */
    EventLuaTiltShift(307),

    /** The payload of EventLuaWideCamera is in docs/code-notes.md. */
    EventLuaWideCamera(308),

    /** The payload of EventLuaBloom is in docs/code-notes.md. */
    EventLuaBloom(309),

    /** The payload of EventLuaDepthOfField is in docs/code-notes.md. */
    EventLuaDepthOfField(310),

    /** The payload of EventLuaShade is in docs/code-notes.md. */
    EventLuaShade(311),

    /** The payload of EventLuaSun is in docs/code-notes.md. */
    EventLuaSun(312),
}
