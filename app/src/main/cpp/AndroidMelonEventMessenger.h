#ifndef ANDROIDMELONEVENTMESSENGER_H
#define ANDROIDMELONEVENTMESSENGER_H

#include <MelonEventMessenger.h>

class AndroidMelonEventMessenger : public MelonDSAndroid::MelonEventMessenger
{
public:
    void onRumbleStart(int durationMs) override;
    void onRumbleStop() override;
    void onEmulatorStop(melonDS::Platform::StopReason reason) override;
    void onVulkanFailed(bool wasRunning, bool isOpenGlUsed) override;
    void onMultiplayerSessionChanged(bool isOn) override;
    void onPlayingWithOthersChanged(bool isPlaying) override;

    void onAchievementPrimed(long achievementId) override;
    void onAchievementTriggered(long achievementId) override;
    void onAchievementUnprimed(long achievementId) override;
    void onAchievementProgressUpdated(long achievementId, unsigned int current, unsigned int target, std::string progress) override;
    void onLeaderboardAttemptStarted(long leaderboardId) override;
    void onLeaderboardAttemptUpdated(long leaderboardId, std::string formattedValue) override;
    void onLeaderboardAttemptCanceled(long leaderboardId) override;
    void onLeaderboardAttemptCompleted(long leaderboardId, int value, std::string formattedValue) override;

    void onLuaScriptStopped(int scriptId, const std::string& error) override;
    void onLuaSwapScreens(int scriptId, bool swapped) override;
    void onLuaShowControls(int scriptId, bool visible) override;
    void onLuaFastForward(int scriptId, bool enabled) override;
    void onLuaStorageSaved() override;
    void onLuaSetLayout(int scriptId, const std::string& optionKey) override;
    void onLuaTiltShift(int scriptId, float top, float bottom, float center, float width, float radius, float saturation, float contrast, float color) override;
    void onLuaBloom(int scriptId, float strength, float threshold, float radius, float vignette, float vignetteSize, bool onlyThreeD, float haze,
        int hazeColor, float hazeStart, float hazeFalloff, bool lights, float lightThreshold, float lightStrength) override;
    void onLuaDepthOfField(int scriptId, float strength, float radius, float focusX, float focusY, float focusDepth, float range, float falloff) override;
    void onLuaShade(int scriptId, float strength, float radius, float range, int color) override;
    void onLuaSun(int scriptId, float strength, const std::array<float, 3>& direction, const std::array<float, 3>& up, float length, int steps,
        float bias, float softness, int color, float nearLimit) override;
    void onLuaWideCamera(int scriptId, float zoom, bool hasPan, float pan, bool holdNative, bool hasPanY, float panY) override;
    void onLuaStateLoaded() override;

    // Fired by the emulator thread itself, as no core knows of the wait
    static constexpr int EVENT_SAVE_FINISHING = 104;

private:
    // Event type constants
    static constexpr int EVENT_RUMBLE_START = 100;
    static constexpr int EVENT_RUMBLE_STOP = 101;
    static constexpr int EVENT_EMULATOR_STOP = 102;
    static constexpr int EVENT_VULKAN_FAILED = 103;
    static constexpr int EVENT_MULTIPLAYER_SESSION_CHANGED = 105;
    static constexpr int EVENT_PLAYING_WITH_OTHERS_CHANGED = 106;

    static constexpr int EVENT_RA_ACHIEVEMENT_PRIMED = 200;
    static constexpr int EVENT_RA_ACHIEVEMENT_TRIGGERED = 201;
    static constexpr int EVENT_RA_ACHIEVEMENT_UNPRIMED = 202;
    static constexpr int EVENT_RA_ACHIEVEMENT_PROGRESS_UPDATED = 203;
    static constexpr int EVENT_RA_LBOARD_ATTEMPT_STARTED = 210;
    static constexpr int EVENT_RA_LBOARD_ATTEMPT_UPDATED = 211;
    static constexpr int EVENT_RA_LBOARD_ATTEMPT_CANCELED = 212;
    static constexpr int EVENT_RA_LBOARD_ATTEMPT_COMPLETED = 213;

    static constexpr int EVENT_LUA_SCRIPT_STOPPED = 300;
    static constexpr int EVENT_LUA_SWAP_SCREENS = 301;
    static constexpr int EVENT_LUA_SHOW_CONTROLS = 302;
    static constexpr int EVENT_LUA_FAST_FORWARD = 303;
    static constexpr int EVENT_LUA_STORAGE_SAVED = 304;
    static constexpr int EVENT_LUA_SET_LAYOUT = 305;
    static constexpr int EVENT_LUA_STATE_LOADED = 306;
    static constexpr int EVENT_LUA_TILT_SHIFT = 307;
    static constexpr int EVENT_LUA_WIDE_CAMERA = 308;
    static constexpr int EVENT_LUA_BLOOM = 309;
    static constexpr int EVENT_LUA_DEPTH_OF_FIELD = 310;
    static constexpr int EVENT_LUA_SHADE = 311;
    static constexpr int EVENT_LUA_SUN = 312;
};

#endif // ANDROIDMELONEVENTMESSENGER_H
