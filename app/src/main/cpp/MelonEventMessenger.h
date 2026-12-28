#ifndef MELONEVENTMESSENGER_H
#define MELONEVENTMESSENGER_H

#include <array>
#include <string>
#include <Platform.h>

namespace MelonDSAndroid
{

class MelonEventMessenger
{
public:
    virtual void onRumbleStart(int durationMs) = 0;
    virtual void onRumbleStop() = 0;
    virtual void onEmulatorStop(melonDS::Platform::StopReason reason) = 0;
    // Vulkan didn't start, or failed after it drew ([wasRunning]); the game goes on with OpenGL, or software if that failed too. Emulator thread.
    virtual void onVulkanFailed(bool wasRunning, bool isOpenGlUsed) = 0;

    // A session, a join or a discovery started or ended; any thread. Only Android has something to do then (its Wi-Fi locks)
    virtual void onMultiplayerSessionChanged(bool isOn) {}
    // EmulatorCore::isPlayingWithOthers() changed; emulator thread, after a frame
    virtual void onPlayingWithOthersChanged(bool isPlaying) {}

    virtual void onAchievementPrimed(long achievementId) = 0;
    virtual void onAchievementTriggered(long achievementId) = 0;
    virtual void onAchievementUnprimed(long achievementId) = 0;
    virtual void onAchievementProgressUpdated(long achievementId, unsigned int current, unsigned int target, std::string progress) = 0;
    virtual void onLeaderboardAttemptStarted(long leaderboardId) = 0;
    virtual void onLeaderboardAttemptUpdated(long leaderboardId, std::string formattedValue) = 0;
    virtual void onLeaderboardAttemptCanceled(long leaderboardId) = 0;
    virtual void onLeaderboardAttemptCompleted(long leaderboardId, int value, std::string formattedValue) = 0;

    // Lua scripts, called on the emulator thread, where [scriptId] is the script's position in the list the app sent
    virtual void onLuaScriptStopped(int scriptId, const std::string& error) = 0;
    virtual void onLuaSwapScreens(int scriptId, bool swapped) = 0;
    virtual void onLuaShowControls(int scriptId, bool visible) = 0;
    virtual void onLuaFastForward(int scriptId, bool enabled) = 0;
    // [optionKey] is one of the script's layout options, or empty to go back to the player's layout
    virtual void onLuaSetLayout(int scriptId, const std::string& optionKey) = 0;
    // melon.screen.tilt_shift()'s clamped values; strengths are 0 and color is negative when the effect is off.
    virtual void onLuaTiltShift(int scriptId, float top, float bottom, float center, float width, float radius, float saturation, float contrast, float color) = 0;
    // Clamped melon.screen bloom, vignette and haze values; strength 0 means off.
    virtual void onLuaBloom(int scriptId, float strength, float threshold, float radius, float vignette, float vignetteSize, bool onlyThreeD,
        float haze, int hazeColor, float hazeStart, float hazeFalloff, bool lights, float lightThreshold, float lightStrength) = 0;
    // Clamped melon.screen.depth_of_field() values; strength 0 is off, negative focusDepth reads depth at the focus point.
    virtual void onLuaDepthOfField(int scriptId, float strength, float radius, float focusX, float focusY, float focusDepth, float range, float falloff) = 0;
    // Clamped melon.screen.shade() values; strength 0 is off.
    virtual void onLuaShade(int scriptId, float strength, float radius, float range, int color) = 0;
    // Clamped melon.screen.sun() values with direction and up normalized; strength 0 is off.
    virtual void onLuaSun(int scriptId, float strength, const std::array<float, 3>& direction, const std::array<float, 3>& up, float length,
        int steps, float bias, float softness, int color, float nearLimit) = 0;
    // Clamped melon.wide requests; all off when the script asks for nothing.
    virtual void onLuaWideCamera(int scriptId, float zoom, bool hasPan, float pan, bool holdNative, bool hasPanY, float panY) = 0;
    // A script loaded one of its savestates
    virtual void onLuaStateLoaded() = 0;
    // Snapshots of the scripts' storage are waiting in LuaStorage's outbox (a wake-up only, without data)
    virtual void onLuaStorageSaved() = 0;
};

}

#endif // MELONEVENTMESSENGER_H
