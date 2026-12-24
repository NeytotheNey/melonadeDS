// Posts emulator-thread events to the UI thread, which runs them at its next Drain().
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "MelonEventMessenger.h"
#include "camera/WideCamera.h"
#include "render/PresentFrame.h"

namespace melonDS { class Firmware; }

namespace Frontend
{

class MicInput;

class DesktopEventMessenger : public MelonDSAndroid::MelonEventMessenger
{
public:
    // UI thread: what to do when the emulator stops (the core's SignalStop), set before the emulator thread starts
    std::function<void(melonDS::Platform::StopReason)> OnStop;
    // UI thread: Vulkan failed and the game goes on with OpenGL, or software if that failed too
    std::function<void(bool isOpenGlUsed)> OnVulkanFailed;
    // UI thread: the Rumble Pak's motor on (for up to [durationMs]) and off
    std::function<void(int durationMs)> OnRumble;
    std::function<void()> OnRumbleStop;
    // UI thread: the Lua script requests, as the app's EmulatorEvent.Lua* events carry them.
    std::function<void(int scriptId, const std::string& error)> OnLuaScriptStopped;
    std::function<void(int scriptId, bool swapped)> OnLuaSwapScreens;
    std::function<void(int scriptId, bool visible)> OnLuaShowControls;
    std::function<void(int scriptId, bool enabled)> OnLuaFastForward;
    std::function<void(int scriptId, const std::optional<std::string>& optionKey)> OnLuaSetLayout;
    std::function<void(int scriptId, const TiltShift& tiltShift)> OnLuaTiltShift;
    std::function<void(int scriptId, const Bloom& bloom)> OnLuaBloom;
    std::function<void(int scriptId, const DepthOfField& depthOfField)> OnLuaDepthOfField;
    std::function<void(int scriptId, const Shade& shade)> OnLuaShade;
    std::function<void(int scriptId, const Sun& sun)> OnLuaSun;
    std::function<void(int scriptId, const WideCameraRequest& request)> OnLuaWideCamera;
    std::function<void()> OnLuaStateLoaded;
    // Emulator thread: the same, at once, before the game runs on from that state.
    std::function<void()> OnLuaStateLoadedNow;
    // Any thread: LuaStorage snapshots are waiting for the IO-thread save.
    std::function<void()> OnLuaStorageSaved;

    // Emulator thread, at once: the game wrote into the firmware.
    std::function<void(const melonDS::Firmware& firmware)> OnFirmwareWrite;
    // what the core's microphone calls go to, set before the first game
    MicInput* Mic = nullptr;

    // Runs [task] on the UI thread at its next Drain(); any thread
    void Post(std::function<void()> task);
    // UI thread: runs what was posted since the last call, in order; false when there was nothing
    bool Drain();
    // UI thread: drops the ended session's Lua events so an old script cannot reach the next session.
    void EndLuaSession() { LuaSession++; }

    void onRumbleStart(int durationMs) override;
    void onRumbleStop() override;
    void onEmulatorStop(melonDS::Platform::StopReason reason) override;
    void onVulkanFailed(bool wasRunning, bool isOpenGlUsed) override;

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
    void onLuaStorageSaved() override;

private:
    // Post, for a Lua event: dropped if its session ended before it runs
    void PostLua(std::function<void()> task);

    std::mutex Lock;
    std::vector<std::function<void()>> Pending;
    // the Lua events' session, bumped by the UI thread and read by the emulator thread as it posts
    std::atomic<unsigned> LuaSession = 0;
};

}
