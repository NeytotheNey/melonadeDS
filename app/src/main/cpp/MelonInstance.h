#ifndef MELONINSTANCE_H
#define MELONINSTANCE_H

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include "Args.h"
#include "Configuration.h"
#include "EmulatorCore.h"
#include "GLThread.h"
#include "LanSession.h"
#include "NDS.h"
#include "WideMelon.h"
#include "MelonTypes.h"
#include "SaveManager.h"
#include "RewindManager.h"
#include "renderer/Adaptive3DController.h"
#include "renderer/DynamicResController.h"
#include "renderer/FrameQueue.h"
#include "renderer/LookAround.h"
#include "renderer/Renderer.h"
#include "renderer/ScreenshotRenderer.h"
#include "retroachievements/RetroAchievementsManager.h"
#include "net/Net.h"
#include "debug/DebugProperties.h"
#include "scripting/LuaEngine.h"
#include "gamestate/BattleNetworkMap.h"
#include "gamestate/KirbyMap.h"
#include "gamestate/WideCulling.h"
#include "gamestate/GameState.h"

using namespace melonDS;

namespace MelonDSAndroid
{

class MelonInstance : public LuaHost, public EmulatorCore
{

public:
    MelonInstance(int instanceId, std::shared_ptr<EmulatorConfiguration> configuration, std::unique_ptr<melonDS::NDSArgs> args, std::shared_ptr<Net> net, std::unique_ptr<ScreenshotRenderer> screenshotRenderer, int consoleType);
    ~MelonInstance();

    int getInstanceId() { return instanceId; };

    bool loadRom(std::string romPath, std::string sramPath);
    bool loadGbaRom(std::string romPath, std::string sramPath);
    void loadRumblePak();
    void loadGbaMemoryExpansion();
    void loadMotionPakHomebrew();
    void loadMotionPakRetail();
    bool bootFirmware();
    void start() override;
    void reset() override;
    // [presentDueTimeNs] is the vsync the frame is meant to be presented on, or 0 to present it as soon as possible
    melonDS::u32 runFrame(int64_t presentDueTimeNs) override;
    void stop() override;
    // Moves the RTC forward to the device's time if it has fallen behind; must only be called while the emulator thread is parked
    void syncDateTimeToDevice();

    void updateMotionData(float ax, float ay, float az, float rx, float ry, float rz);
    /** Sets the top screen's 3D width (even, 256..768) and margin (0..128) together before the next frame; any thread. */
    void setWideView(int width, int margin) { requestedWideView.store(packWideView(width, margin), std::memory_order_relaxed); }
    /** Columns and rows past the wide view the camera wants for looking around, negative for fewer; from the next frame, any thread. */
    void setLookBand(const LookBand& band) { requestedLookBand.store(packLookBand(band), std::memory_order_relaxed); }
    /** The LookLimits of the frames, which follow setLookBand() on all renderers but Software: left, right and rows from the lowest byte up, then a 1; 0 for none; any thread. */
    int getLookLimits() const { return lookLimits.load(std::memory_order_relaxed); }
    // Whether the frontend wants each frame's depth (Frame::depthTexture) whatever the scripts ask for (the desktop's --dof); any thread
    void setDepthWanted(bool wanted) { isFrontendDepthWanted.store(wanted, std::memory_order_relaxed); }
    // Sun shadows OpenGL and Vulkan draw while no script asks for its own (desktop --sun); emulator thread, between frames.
    void setFrontendSun(const melonDS::SunShadows& sun) { frontendSun = sun; }
    // Sun guard band in DS pixels, and whether it goes on all four sides; emulator thread, between frames.
    void setFrontendSunGuard(int guard, bool allSides = false)
    {
        frontendSunGuard = std::clamp(guard, 0, WideMelon::MaxMargin);
        isSunGuardOnAllSides = allSides;
    }
    // Debug (desktop --wide-shift): a view shift on top of the guard band; emulator thread, between frames.
    void setDebugViewShift(int x, int y)
    {
        debugViewShiftX = x;
        debugViewShiftY = y;
    }
    // Texture hashes OpenGL and Vulkan leave out while no script hides any (desktop --hide-textures); emulator thread.
    void setFrontendHiddenTextures(std::vector<u32> hashes) { frontendHiddenTextures = std::move(hashes); }
    // The texture hashes it flags as lights while no script lights any (the desktop's --light-textures); emulator thread, between frames
    void setFrontendLightTextures(std::vector<u32> hashes) { frontendLightTextures = std::move(hashes); }
    // Texture hashes handed over as 2D while no script marks any (desktop --ui-textures); emulator thread.
    void setFrontendUiTextures(std::vector<u32> hashes) { frontendUiTextures = std::move(hashes); }
    // Texture hashes depth of field focuses on while no script lists any (desktop --focus-textures); emulator thread.
    void setFrontendFocusTextures(std::vector<u32> hashes) { frontendFocusTextures = std::move(hashes); }
    float getMotionData(MotionQueryType type);
    void touchScreen(u16 x, u16 y);
    void releaseScreen();
    void pressKey(u32 key) override;
    void releaseKey(u32 key) override;
    int readAudioOutput(s16* buffer, int length) override;
    void setAudioOutputSkew(double skew) override;
    /** Drops the oldest SPU output samples above [thresholdFrames], keeping [keepFrames]; returns how many it dropped. */
    int trimAudioOutput(int thresholdFrames, int keepFrames) override;
    // Frames waiting in the SPU output ring, for the audio diagnostics (takes the SPU's audio lock)
    int getAudioOutputBufferFill() override;
    int getTargetFps() const override { return EMULATOR_TARGET_FPS; }
    int getLinesPerFrame() const override { return LINES_PER_FRAME; }
    int64_t getFrameStartLeadNs() const override { return FRAME_START_LEAD_NS; }
    double getNativeFrameRate() const override { return NATIVE_FRAME_RATE; }
    bool takeScreenshot(int& width, int& height) override;
    void loadCheats(std::list<Cheat> cheats);
    int sendNetPacket(u8* data, int length);
    int receiveNetPacket(u8* data);
    // The game's local wireless over the network; any thread, and it may outlive the instance, which closes it
    const std::shared_ptr<LanSession>& getLanSession() const { return lanSession; }
    bool isPlayingWithOthers() const override { return isDsOnline.load(std::memory_order_relaxed) || lanSession->isLinked(); }

    Frame* getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs) override;
    void abortPresentationWait() override { frameQueue.abortPresentWait(); }
    uint64_t getNewestFrameSequence() override { return frameQueue.getNewestFrameSequence(); }
    // Whether the emulated console was asleep (lid closed) during the last frame, in which case no frames are presented
    bool isSleeping() { return sleeping.load(std::memory_order_relaxed); }
    // Logs the CPU heartbeat and exception checks for the debug log; emulator thread, between frames
    void logDebugFrameState(bool isFastForward, float fps, int64_t lastFrameWorkNs);
    // The kernel thread ID of the core's 2D render thread, or 0 while threaded 2D is off or the thread hasn't started; emulator thread only
    pid_t getGpu2DThreadId();
    // The same for the thread that runs the OpenGL work, or 0 while the emulator thread does
    pid_t getGlThreadId();
    // [workNs], or if longer the last finished frame's time from its start to the end of its OpenGL jobs; emulator thread only
    int64_t getFrameWorkNs(int64_t workNs) const { return glThread ? std::max(workNs, glFrameWorkNs.load(std::memory_order_relaxed)) : workNs; }
#ifdef MELONADE_DEBUG_TOOLS
    // Takes and zeroes the capture readback stats the 3D renderer summed since the last call; emulator thread only.
    void takeCaptureStats(CaptureStats& stats);
#endif
    /** Adaptive 3D: frame [workNs] against [budgetNs], [isSteady] if paced at normal speed; sets GPU::Adaptive3D; emulator thread only. */
    void updateAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady)
    {
        if (adaptive3DMode != 0) [[unlikely]]
            runAdaptive3D(workNs, budgetNs, isSteady);
    }

    /**
     * The "Dynamic resolution (Experimental)" setting or debug.melonade.dynres (dynResMode): after each frame, its emulator thread [workNs]
     * against [budgetNs], and whether it was paced at normal speed ([isSteady]). Picks the OpenGL or Vulkan renderer's scale for the next frames and logs
     * the DYNRES line; does nothing while the mode is off. Emulator thread only
     */
    void updateDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady)
    {
        if (dynResMode != 0) [[unlikely]]
            runDynamicRes(workNs, budgetNs, isSteady);
    }

    void updateConfiguration(std::shared_ptr<EmulatorConfiguration> newConfiguration);
    void requestNdsSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength);
    void requestGbaSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength);
    void syncNdsSaveFromState(const u8* saveData, u32 saveLength);
    void syncGbaSaveFromState(const u8* saveData, u32 saveLength);
    void requestFirmwareSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength);
    bool saveState(Savestate* state);
    bool loadState(Savestate* state);
    // A player's slot file, as large as melonDS's default savestate buffer
    size_t getMaxStateSize() const override { return Savestate::DEFAULT_SIZE; }
    size_t serializeState(u8* buffer, size_t size) override;
    bool deserializeState(const u8* data, size_t size) override;
    RewindWindow getRewindWindow() override;
    bool loadRewindState(RewindSaveState rewindSaveState) override;
    void setupAchievements(
        std::list<RetroAchievements::RAAchievement> achievements,
        std::list<RetroAchievements::RALeaderboard> leaderboards,
        std::optional<std::string> richPresenceScript
    ) override;
    void unloadRetroAchievementsData() override;
    std::string getRichPresenceStatus() override;
    std::vector<RetroAchievements::RARuntimeAchievement> getRuntimeAchievements() override;
    void setAchievementsProgressHandler(RetroAchievements::ProgressHandler* handler) override { retroAchievementsManager->SetProgressHandler(handler); }
    bool areSavesPending() const override;
    // Any thread: areSavesPending() for the DS game's own save, without the GBA slot's and the firmware's
    bool isNdsSavePending() const;
    std::string getFailedSavePath() const override;
    bool writeSaves() override;
    void setSavesHeld(bool held) override;
    void hurrySaves() override;
    bool isSaving() override;
    void setSavesHurriedByPause(bool hurried) override;
    void finishRewindScreenshot(bool wait) override;
    void savePipelineCache();
    void updateWideCamera(float x, float zoom, float y) { luaEngine.updateWideCamera(x, zoom, y); }
    LuaEngine& getLuaEngine() override { return luaEngine; }
    // The known Pokemon game's scene for the WideMelon camera (GameState::pollScene), GameState::Unknown for other games; any thread
    int pollGameScene() { return gameState.pollScene(); }

#ifndef __ANDROID__
    // The desktop's command-line switches over the configuration, before the first frame.
    void setDebugOverrides(const DebugProperties::Overrides& overrides) { debugOverrides = overrides; isRenderConfigurationDirty = true; }
    // The console and the renderer in use, for the desktop's scripted runs and title; emulator thread, between frames
    melonDS::NDS* getNds() { return nds; }
    Renderer getCurrentRenderer() const { return currentRenderer; }
#endif

    // LuaHost, for the scripts; emulator thread, between frames
    System getLuaSystem() const override { return System::Ds; }
    void getLuaGameInfo(std::string& code, std::string& title) override;
    const char* getLuaScene() override;
    const char* readLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32& value) override;
    const char* writeLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32 value) override;
    bool saveLuaState(std::vector<melonDS::u8>& data) override;
    bool loadLuaState(const std::vector<melonDS::u8>& data) override;

private:
    // Before each frame's updateRenderer(): a Vulkan renderer that failed is replaced by OpenGL there.
    void checkVulkanFailure();
    // From updateRenderer(), once it is known what draws in Vulkan's place: logs why it failed and tells the player.
    void reportVulkanFailure();
    void updateRenderer();
    // After updateRenderer(), or when the last script stopped: gives the OpenGL context to its own thread on a Shield TV, or as the glthread
    // switch says, but never while a script runs; emulator thread only.
    void startGlThread();
    // Whether a script started while the thread runs, or the last one stopped while it's off for that; emulator thread only.
    bool hasLuaChangedGlThread() const;
    // Before updateRenderer(), or when a script started: finishes the thread's jobs and takes the context back; emulator thread only.
    void stopGlThread();
    // Makes the context the thread had current here again, or sets hasLostGlContext
    void takeGlContextBack();
    // Whether this thread waits for each OpenGL job of the frame, as Lua and depth effects share more with them than the core does.
    bool needsGlThreadSync(bool isDepthWanted);
    // Runs [job] on the OpenGL thread and waits for it, or runs it here without the thread
    template <typename F>
    void runGl(melonDS::GLThread::Reason reason, F job)
    {
        if (glThread) [[unlikely]]
            glThread->Run(reason, job);
        else
            job();
    }
    // Queues [job], which keeps what it needs by value, on the OpenGL thread, or runs it here without the thread
    template <typename F>
    void postGl(F job)
    {
        if (glThread) [[unlikely]]
            glThread->Post(melonDS::GLThread::Kind_Frame, job);
        else
            job();
    }
    // Before each frame: applies the GPU 2D shadow mode, wide battle modes, field edge carry and weather wings; emulator thread.
    void applyShadow2DMode();
    void setBatteryLevels();
    void setDateTime();
    void saveRewindState(RewindSaveState* rewindSaveState);
    // Emulator thread, before a frame: the last capture's screenshot into its state, then the rewind settings from updateConfiguration()
    void applyRewindSettings();
    // Emulator thread, before a frame: hands the cheats from loadCheats() to the AR engine, which reads them during the frame
    void applyPendingCheats();
    // loadState() without telling the scripts, and without a backup
    bool restoreState(Savestate* state);
    // restoreState(), going back to the state from before if the load fails, without telling the scripts
    bool loadStateWithBackup(Savestate* state);
    // Whether LuaEngine::runFrame() ran, which LuaEngine::endFrame() must then follow
    bool runLuaFrame();
    // Before each frame and updateRenderer(): the view for the camera's look band, the sun guard band, then the render view from both; emulator thread.
    void updateLookView();
    void updateSunGuard();
    void updateRenderView();
    // runFrame() step, after applyShadow2DMode(): the screens' output need and deband the renderer gets, once they held for a while.
    void updateOutputNeed();
    // getFrameSize() for the frame begin: the frame texture's width and height, and the top screen's layout in DS pixels.
    struct FrameSize
    {
        int width;
        int height;
        int topScreenWidth;
        int topScreenMargin;
        FrameGuard topScreenGuard;
        // Frame::viewOffsetX and Y
        int viewOffsetX;
        int viewOffsetY;
    };
    // runFrame() step, after updateOutputNeed(): gives the GPU renderer the output need, then the frame's size at its scale.
    FrameSize getFrameSize();
    // Whether the frame needs depth (Frame::depthTexture); emulator thread, before the frame
    bool isFrameDepthWanted();
    // While a script runs, as it can turn on a depth effect in the middle of the game; does nothing once the programs are there.
    void prepareDepthEffects();
    // runFrame() step, after getFrameSize(): the frame to render to at [frameSize], with depth when an effect wants it.
    Frame* beginFrame(const FrameSize& frameSize, bool isDepthWanted);
    // runFrame() step on GL and Compute, after the shader compile: the frame's textures for compositor [outputBuffer], the sun and the texture lists.
    void setRendererInputs(Frame* renderFrame, int outputBuffer);
    // runFrame() step, after the frame ran: the software screens into the frame, or the layout compositor [outputBuffer] drew it with.
    void setFrameOutputLayout(Frame* renderFrame, bool isRendererAccelerated, int outputBuffer, bool hasMapWings);
    // runFrame() step, after the frame and Lua's endFrame(): queues the two steps around it as the frame's last OpenGL job; true while the DS sleeps.
    bool endFrame(bool isRendererAccelerated, int outputBuffer, int64_t presentDueTimeNs, std::chrono::steady_clock::time_point frameStart);
    // endFrame()'s job, after setFrameOutputLayout(): the drawings, then the frame queued or, in DS sleep, dropped.
    void pushFrame(Frame* renderFrame, bool isSleeping, int64_t presentDueTimeNs);
    // runFrame() step, last, after frame++: the player's screenshot and the rewind capture of the frame just pushed, when due.
    void captureFrame(bool isSleeping, bool isRendererAccelerated);
    // Notes the view the GPU renderer resolved with the guard it was asked for, for getFrameCrop().
    void noteRenderView(const FrameGuard& guard);
    // The guard noted with this view, null without one
    const FrameGuard* findNotedGuard(int width, int margin, int shiftX, int shiftY) const;
    // The guard band in the frame the renderer is about to draw (frameGuardFor), or what a camera that looks around can't show (lookCrop).
    FrameCrop getFrameCrop();
    // updateAdaptive3D() while the mode is on
    void runAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady);
    // From updateRenderer(): the mode from the setting or the switch, and on a change the divisor, the auto mode and the log start over
    void applyAdaptive3DMode(int mode);
#ifdef MELONADE_DEBUG_TOOLS
    // debug.melonade.onescreen: runFrame() without the DS, presenting a one-screen test pattern; emulator thread.
    u32 runOneScreenTestPatternFrame(int64_t presentDueTimeNs);
#endif
    // updateDynamicRes() while the mode is on
    void runDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady);
    // From updateRenderer(), before the renderer gets its settings: the [mode] from the setting or the switch, off while [adaptive3D] is on or
    // the renderer isn't OpenGL, and on a change of it, of the setting's [userScale] or of the renderer ([isNewRenderer]) the scale goes back to
    // the user's
    void applyDynamicResMode(int mode, int adaptive3D, int userScale, bool isNewRenderer);

private:
    // 263 scanlines a frame, of which 192 are visible
    static constexpr int LINES_PER_FRAME = 263;
    // Starts frames before the compositor and audio threads, which run over any app thread, wake for the vsync (docs/code-notes.md, Frame pacing)
    static constexpr int64_t FRAME_START_LEAD_NS = 4500000;
    // A float on purpose: the audio skew on Android is computed from exactly this value
    static constexpr float NATIVE_FRAME_RATE = 59.8260982880808f;

    int instanceId;
    int consoleType;
    NDS* nds;
    std::shared_ptr<Net> net;
    // Before the console is made, whose wifi uses it
    const std::shared_ptr<LanSession> lanSession;

    std::atomic_bool sleeping = false;
    // As of the last frame
    std::atomic_bool isDsOnline = false;
    // What the messenger was last told; emulator thread only
    bool wasPlayingWithOthers = false;
    std::atomic<float> motionData[6] = { 0.0f, 0.0f, 9.80665f, 0.0f, 0.0f, 0.0f };

    std::unique_ptr<RetroAchievements::RetroAchievementsManager> retroAchievementsManager;
    std::unique_ptr<SaveManager> ndsSave;
    std::unique_ptr<SaveManager> gbaSave;
    std::unique_ptr<SaveManager> firmwareSave;
    // Written by the UI thread, and read by the emulator thread while a Lua script changes the input
    std::atomic<u32> inputMask;
    // The player's touch, packed by PackedTouch (MelonInstanceInternal.h), or 0 when not touching
    std::atomic<u32> userTouch = 0;
    // While set, the emulator thread applies the input before each frame (the player's, as changed by the scripts) instead of the UI thread
    std::atomic_bool isLuaInputActive = false;
    // Before luaEngine, which uses it until the scripts stop (melon.game.state())
    GameState gameState;
    BattleNetworkMap battleNetworkMap;
    KirbyMap kirbyMap;
    WideCulling wideCulling;
    LuaEngine luaEngine;
    // EmulatorConfiguration::luaDrawingsInScreenshots for the emulator thread, since the configuration can be replaced on another thread
    std::atomic_bool luaDrawingsInScreenshots = false;
    // setDepthWanted(), read by the emulator thread before each frame
    std::atomic_bool isFrontendDepthWanted = false;
    // setFrontendSun(), emulator thread only
    melonDS::SunShadows frontendSun {};
    // setFrontendSunGuard(), emulator thread only
    int frontendSunGuard = 0;
    bool isSunGuardOnAllSides = false;
    // Sun guard band in DS pixels per side; a higher request applies at once, a lower one after SUN_GUARD_HOLD_FRAMES.
    FrameGuard sunGuard {};
    FrameGuard pendingSunGuard {};
    std::array<int, 4> pendingSunGuardFrames {};
    // The last valid depth camera a frame came with (OutputLayout::Camera), for the guard band's sides; emulator thread only
    std::array<float, 16> sunCameraProjection {};
    std::array<float, 4> sunCameraViewport {};
    bool hasSunCamera = false;
    // Ring of views the GPU renderer resolved with their guards, so older frames crop correctly; emulator thread only.
    struct RenderViewNote
    {
        int width;
        int margin;
        int shiftX;
        int shiftY;
        FrameGuard guard;
    };
    std::array<RenderViewNote, 16> renderViewNotes {};
    int renderViewNoteCount = 0;
    int renderViewNoteNext = 0;
    // setFrontendHiddenTextures(), emulator thread only
    std::vector<u32> frontendHiddenTextures;
    // setFrontendLightTextures(), emulator thread only
    std::vector<u32> frontendLightTextures;
    // setFrontendUiTextures(), emulator thread only
    std::vector<u32> frontendUiTextures;
    // setFrontendFocusTextures(), emulator thread only
    std::vector<u32> frontendFocusTextures;
    // Depth of field focus state as it eases between scenes (updateDepthFocus); emulator thread only.
    float focusDistance = -1.0f;
    bool isFocusWBuffer = false;
    u32 focusScene = 0;
    int focusMissingFrames = 0;
    // A new layout's focus (the renderer's DepthFocus) eased into the state above; returns Frame::depthFocus
    float updateDepthFocus(const melonDS::DepthCamera& camera);
    // Top screen 3D width and margin as shown by the emulator thread; they follow setWideView() only.
    int wideViewWidth;
    int wideViewMargin;
    // The view the GPU renderer is told to draw (updateRenderView): the shown one, widened by the sun's guard band on OpenGL and Vulkan
    int renderViewWidth;
    int renderViewMargin;
    // The view's shift and the guard band in it, sunGuard as far as it fits; shift without the debug one.
    int renderViewShiftX = 0;
    int renderViewShiftY = 0;
    FrameGuard renderViewGuard {};
    // The view the camera's window can be in: the zoom step's, or a bigger one moved to where it looks (setLookBand); emulator thread only
    LookView lookView;
    SunGuardView shownView {};
    // Whether that isn't the zoom step's, and from then on until every frame is back in the middle (getFrameCrop); emulator thread only
    bool isLookViewShown = false;
    bool isLookingAround = false;
    // The views the last two frames' polygons were built for, and how long ago the engines' screens last swapped; emulator thread only
    std::array<SunGuardView, 2> lastDrawnViews {};
    int framesSinceScreenSwap = 0;
    bool wasScreenSwapped = false;
    // Whether the game is one with maps of its own for the wings (KirbyMap, BattleNetworkMap) and the view is wide; emulator thread only
    bool isWideMapGame = false;
    // How far those wings go, none for other games and for screens without them; emulator thread only
    std::optional<LookLimits> wideMapLimits;
    // setDebugViewShift(), emulator thread only
    int debugViewShiftX = 0;
    int debugViewShiftY = 0;
    // Packed into one value so a frame never gets the new width with the old margin; any thread.
    std::atomic<u32> requestedWideView;
    static u32 packWideView(int width, int margin) { return ((u32) width & 0xFFFF) | (((u32) margin & 0xFFFF) << 16); }
    // One value too, 16 bits a side; any thread.
    std::atomic<u64> requestedLookBand = 0;
    static u64 packLookBand(const LookBand& band)
    {
        return (u64) (u16) band.left | ((u64) (u16) band.right << 16) | ((u64) (u16) band.top << 32) | ((u64) (u16) band.bottom << 48);
    }
    static LookBand unpackLookBand(u64 packed) { return { (s16) packed, (s16) (packed >> 16), (s16) (packed >> 32), (s16) (packed >> 48) }; }
    // getLookLimits(), written by the emulator thread each frame
    std::atomic_int lookLimits = 0;
    static int packLookLimits(const LookLimits& limits) { return limits.left | (limits.right << 8) | (limits.rows << 16) | (1 << 24); }
    // GPU::OutputCap need and deband: a new value replaces the old one only after OUTPUT_NEED_STABLE_FRAMES frames.
    int outputScaleNeed = 0;
    int pendingOutputScaleNeed = 0;
    int pendingOutputScaleNeedFrames = 0;
    bool outputDeband = false;
    bool pendingOutputDeband = false;

    // Replaced by updateConfiguration() from other threads, so only used through loadConfiguration() and storeConfiguration().
    std::shared_ptr<EmulatorConfiguration> currentConfiguration;
    FrameQueue frameQueue;
    std::unique_ptr<ScreenshotRenderer> screenshotRenderer;
    RewindManager rewindManager;
    Renderer currentRenderer;
    // The frame in the making, owned by the OpenGL jobs from beginFrame() to the frame's last one
    Frame* renderFrame = nullptr;
    // Has the OpenGL context and runs its jobs while set; emulator thread only
    std::unique_ptr<melonDS::GLThread> glThread;
    // Neither thread could get the context, so no frame runs until the app has stopped the game; emulator thread only
    bool hasLostGlContext = false;
    // startGlThread() left the thread off only because a script runs; emulator thread only
    bool isGlThreadOffForLua = false;
    u64 glFrameEndTicket = 0;
    // Set by the frame's last OpenGL job, read by the emulator thread (getFrameWorkNs)
    std::atomic<int64_t> glFrameWorkNs = 0;
    // The requested renderer whose New() failed and fell back to software; retried only when a different renderer is asked for.
    std::optional<Renderer> failedRenderer;
    // Vulkan failed in this game, so OpenGL draws it; retried only after another renderer was asked for. Emulator thread only.
    bool hasVulkanFailed = false;
    // Why, until reportVulkanFailure() has told it, and whether that was in the middle of the game
    const char* unreportedVulkanFailure = nullptr;
    bool wasVulkanRunning = false;
    // Set by updateConfiguration() from other threads, after it replaced the configuration
    std::atomic_bool isRenderConfigurationDirty;
    // Inputs for applyShadow2DMode(): the setting's shadow mode, Gen 4 battle mode 3, debug override and gpu2dwide.
    int shadow2DSettingMode = 0;
    bool canShadow2DWideBattles = false;
    // Whether field edge carry can be on; set by updateRenderer() for applyShadow2DMode().
    bool canWideField = false;
    // Whether Battle Network 5's or Kirby Super Star Ultra's map can go in the wings; set by updateRenderer() for applyShadow2DMode().
    bool canWideMapGame = false;
    // Whether White 2 weather can go in the wings; set by updateRenderer() for applyShadow2DMode().
    bool canWideWeather = false;
    bool isShadow2DOverridden = false;
    int shadow2DWide = 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    // The debug.melonade.* switches that override settings (see DebugProperties.h), or on the desktop its command line's
    DebugProperties::Overrides debugOverrides;
#endif
#ifdef MELONADE_DEBUG_TOOLS
    // debug.melonade.onescreen, read at game start, and the test pattern's pixels, made then; emulator thread only after that
    bool isOneScreenTestPatternOn = false;
    std::vector<u32> oneScreenTestPattern;
#endif
    // Adaptive 3D mode in effect (0 off, 1 auto, 2 or 3 forced divisor); emulator thread only.
    int adaptive3DMode = 0;
    Adaptive3DController adaptive3DController;
    int adaptive3DLogFrames = 0;
    // Dynamic resolution's mode in effect (0 off, 1 auto, 2 flip) from applyDynamicResMode(), the scale updateRenderer() gives OpenGL or
    // Vulkan in place of the setting's while it's on, whether that scale changed since updateRenderer() last ran, the paced frames since the
    // last flip, the frames since the last DYNRES line, the longest scale change since then and whether the mode was logged as ignored;
    // emulator thread only
    int dynResMode = 0;
    int dynResScale = 1;
    bool isDynResSwitchPending = false;
    int dynResFlipFrames = 0;
    int dynResLogFrames = 0;
    int64_t dynResMaxSwitchNs = 0;
    bool isDynResIgnoredLogged = false;
    DynamicResController dynResController;
    int frame;
    // The frame of the rewind state whose screenshot is still being read back, or -1
    int pendingRewindScreenshotFrame = -1;
    // Set when a mid-frame takeScreenshot() waits one frame for both halves to be composited; emulator thread only
    bool screenshotDeferredForFullFrame = false;
    // The latest list from loadCheats() for the emulator thread's next frame, under pendingCheatsMutex
    std::mutex pendingCheatsMutex;
    std::vector<ARCode> pendingCheats;
    std::atomic_bool hasPendingCheats = false;
    // CRC32 of the loaded ROM file, only worked out while the debug log is on
    bool hasRomCrc32 = false;
    melonDS::u32 romCrc32 = 0;
};

}

#endif
