#ifndef MELONDS_MELONDS_H
#define MELONDS_MELONDS_H

#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "AndroidFileHandler.h"
#include "AndroidCameraHandler.h"
#include "Configuration.h"
#include "FrontendContext.h"
#include "LanSession.h"
#include "MelonEventMessenger.h"
#include "MelonTypes.h"
#include "RewindManager.h"
#include "RomGbaSlotConfig.h"
#include "retroachievements/RAAchievement.h"
#include "retroachievements/RALeaderboard.h"
#include "renderer/FrameQueue.h"
#include "scripting/LuaEngine.h"
#include "types.h"
#include "../GPU.h"
#include <android/asset_manager.h>

using namespace melonDS;

namespace MelonDSAndroid {
    class BattleNetworkCompanion;

    typedef enum {
        ROM,
        FIRMWARE
    } RunMode;

    extern OpenGLContext *openGlContext;
    extern AndroidFileHandler* fileHandler;
    extern AndroidCameraHandler* cameraHandler;
    /** Held while the instance is replaced, destroyed or used by another thread; recursive because presentFrame calls back. */
    extern std::recursive_mutex presentationMutex;

    /** Sets the configuration for the next run and makes its instance; to change it during a run, use updateEmulatorConfiguration(). */
    extern void setup(EmulatorConfiguration emulatorConfiguration, AndroidCameraHandler* androidCameraHandler, std::shared_ptr<MelonEventMessenger> androidEventMessenger, u32* screenshotBufferPointer, int instanceId);
    /** Makes a GBA core for the run, with the game and its save loaded; false if either fails to load. */
    extern bool setupGba(EmulatorConfiguration emulatorConfiguration, std::shared_ptr<MelonEventMessenger> androidEventMessenger, const std::string& romPath, const std::string& savePath, u32* screenshotBufferPointer);
    extern void setCodeList(std::list<Cheat> cheats);
    /** Any thread: the GBA core's cheats, one code each, applied before its next frame; dropped without a GBA core or when [romCrc32] is not the loaded game's. */
    extern void setGbaCheats(std::vector<std::string> codes, u32 romCrc32);
    /** The whole-ROM CRC32 of the loaded GBA game; none without a GBA core. */
    extern std::optional<u32> getGbaRomCrc32();
    extern void setupAchievements(std::list<RetroAchievements::RAAchievement> achievements, std::list<RetroAchievements::RALeaderboard> leaderboards, std::optional<std::string> richPresenceScript);
    extern void unloadRetroAchievementsData();
    extern std::string getRichPresenceStatus();
    extern std::vector<RetroAchievements::RARuntimeAchievement> getRuntimeAchievements();
    extern void updateEmulatorConfiguration(std::unique_ptr<EmulatorConfiguration> emulatorConfiguration);

    /** Returns 0 if all loaded, 1 if the NDS ROM loaded but the GBA ROM failed, 2 if the NDS ROM failed. */
    extern int loadRom(std::string romPath, std::string sramPath, RomGbaSlotConfig* gbaSlotConfig);
    extern int bootFirmware();
    extern void touchScreen(u16 x, u16 y);
    extern void releaseScreen();
    extern void pressKey(u32 key);
    extern void releaseKey(u32 key);
    extern void updateMotionData(float ax, float ay, float az, float rx, float ry, float rz);
    /** New width and margin for the top screen's 3D view during play. */
    extern void setWideView(int width, int margin);
    /** What the camera wants drawn past the wide view (MelonInstance::setLookBand), and how far it can look (getLookLimits); any thread. */
    extern void setLookBand(int left, int right, int top, int bottom);
    extern int getLookLimits();
    /** EXPAND of the running GBA game (GbaCore::setWideView); any thread. */
    extern void setGbaWideView(bool enabled, int sideMargin, int rowMargin, int offsetX, int offsetY);
    /** The running GBA game's companion, which outlives its core for the holder; null without one; any thread. */
    extern std::shared_ptr<BattleNetworkCompanion> getGbaCompanion();
    /** Gives the instance the game's Lua scripts, modules and images; [areStateLoadsAllowed] is false in hardcore. */
    extern void setLuaScripts(std::vector<LuaScriptSource> scripts, std::shared_ptr<const LuaFolderContent> folderContent, bool areStateLoadsAllowed);
    /** Switches a Lua script off until the player switches it on; any thread. */
    extern void disableLuaScript(int scriptId);
    /** Switches a stopped Lua script back on; any thread. */
    extern void enableLuaScript(int scriptId);
    /** Restarts a Lua script with new option values, starting it if off; any thread. */
    extern void restartLuaScript(int scriptId, std::vector<LuaOptionValue> options);
    /** Snapshots changed Lua storage for the app to save; emulator thread only, between frames. */
    extern void flushLuaStorage();
    /** Copies the last rewind capture's screenshot into its state; emulator thread only, between frames. */
    extern void finishRewindScreenshot();
    /** Emulator thread, as it parks: a GBA save in mGBA's wait for more frames goes to the save writer. */
    extern void writePendingGameSave();
    /** Writes the Vulkan pipelines made since the last time to their file, as a paused app can be killed; emulator thread only, between frames. */
    extern void savePipelineCache();
    extern void updateLuaSticks(float leftX, float leftY, float rightX, float rightY);
    // The WideMelon camera's window for melon.wide.camera() (LuaEngine::updateWideCamera)
    extern void updateWideCamera(float x, float zoom, float y);
    extern void start();
    /** The running core's frame rate without fast-forward; call after setup(). */
    extern int getTargetFps();
    /** The running core's scanlines per frame, the unit of loop()'s result; call after setup(). */
    extern int getLinesPerFrame();
    /** The running core's EmulatorCore::getFrameStartLeadNs(); call after setup(). */
    extern int64_t getFrameStartLeadNs();
    /** Runs one frame for the vsync at [presentDueTimeNs] (CLOCK_MONOTONIC ns), or ASAP if 0. */
    extern u32 loop(int64_t presentDueTimeNs);
    /** Logs CPU heartbeat and exception checks; emulator thread only, after loop(), debug log on. */
    extern void logDebugFrameState(bool isFastForward, float fps, int64_t lastFrameWorkNs);
    /** Kernel thread ID of the core's 2D render thread, or 0 when threaded 2D is off; emulator thread only. */
    extern pid_t getGpu2DThreadId();
    /** Kernel thread ID of the core's OpenGL thread, or 0 when the emulator thread draws; emulator thread only. */
    extern pid_t getGlThreadId();
    /** The frame's work time from the emulator thread's [workNs], counting the OpenGL thread's (MelonInstance::getFrameWorkNs); emulator thread only. */
    extern int64_t getFrameWorkNs(int64_t workNs);
#ifdef MELONADE_DEBUG_TOOLS
    /** Fills in and zeroes the capture readback stats; emulator thread only, after loop(). */
    extern void takeCaptureStats(CaptureStats& stats);
#endif
    /** Adaptive 3D input: frame work vs budget and whether paced at normal speed; emulator thread only. */
    extern void updateAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady);
    /** Dynamic resolution input: the same frame's work, budget and pacing (MelonInstance::updateDynamicRes); emulator thread only. */
    extern void updateDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady);
    /** Frames waiting in the SPU output ring for the audio diagnostics; emulator thread only. */
    extern int getAudioOutputBufferFill();
    extern Frame* getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs);
    extern bool isSleeping();
    /** The sequence of the newest frame pushed for presentation, 0 without a core; any thread. */
    extern uint64_t getNewestFrameSequence();
    /** The Pokemon game's scene for the WideMelon camera, -1 for other games; any thread. */
    extern int getGameScene();
    extern void pause();
    extern void resume();
    extern bool isSaving();
    extern void setSavesHurriedByPause(bool hurried);
    extern void syncDateTimeToDevice();
    extern void reset();
    extern bool saveState(const char* path);
    extern bool loadState(const char* path);
    extern bool loadRewindState(melonDS::RewindSaveState rewindSaveState);
    extern RewindWindow getRewindWindow();
    extern bool takeScreenshot(int& width, int& height);
    /** The running DS game's multiplayer session, null without a game or with a GBA game; any thread. */
    extern std::shared_ptr<LanSession> getLanSession();
    extern bool isPlayingWithOthers();
    // Before anything waits for the emulator thread to end the game; any thread
    extern void closeMultiplayerSession();
    extern void stop();
    extern void cleanup();
}

#endif //MELONDS_MELONDS_H
