#include <cstring>
#include <utility>
#include <unistd.h>
#include <android/asset_manager.h>
#include <oboe/Oboe.h>
#include "EmulatorArgsBuilder.h"
#include "MelonDS.h"
#include "MelonDSAudio.h"
#include "OboeCallback.h"
#include "MicInputOboeCallback.h"
#include "OpenGLContext.h"
#include "mic_blow.h"
#include "NDS.h"
#include "GPU.h"
#include "GPU3D.h"
#include "GBACart.h"
#include "OpenGLSupport.h"
#include "GPU3D_ComputeRooms.h"
#include "GPU3D_Vulkan.h"
#include "SPU.h"
#include "Platform.h"
#include "Savestate.h"
#include "MelonInstance.h"
#include "GbaCore.h"
#include "debug/AudioDiagnostics.h"
#ifdef MELONADE_DEBUG_TOOLS
#include "debug/DebugProperties.h"
#endif
#include "RewindManager.h"
#include "ThreadPlacement.h"
#include "ROMManager.h"
#include "AndroidCameraHandler.h"
#include "renderer/ScreenshotRenderer.h"
#include "renderer/FrameQueue.h"
#include "retroachievements/RetroAchievementsManager.h"
#include "net/Net.h"
#include "net/Net_Slirp.h"
#include <fstream>
#include <new>

namespace MelonDSAndroid
{
    OpenGLContext *openGlContext;
    AndroidFileHandler* fileHandler;
    AndroidCameraHandler* cameraHandler;
    // Written by setup() and updateEmulatorConfiguration() under presentationMutex
    static std::shared_ptr<EmulatorConfiguration> currentConfiguration;
    static std::shared_ptr<Net> net;

    // The running DS, or null while a GBA game runs
    static std::shared_ptr<MelonInstance> instance;
    // The running core, DS or GBA, for the calls any core answers; set by setup() or setupGba() and cleared by destroyInstance(), under presentationMutex
    static std::shared_ptr<EmulatorCore> core;
    // A call that holds this for its whole run cannot become the last owner of core, so only destroyInstance() destroys it
    std::recursive_mutex presentationMutex;

    bool setupOpenGlContext();
    void cleanupOpenGlContext();
    void destroyInstance();

    // From setup() only, under presentationMutex and before a game runs, since the emulator thread reads net and the internal files dir unlocked
    static void setConfiguration(EmulatorConfiguration emulatorConfiguration) {
        currentConfiguration = std::make_shared<EmulatorConfiguration>(std::move(emulatorConfiguration));
        frontendContext.internalFilesDir = currentConfiguration->internalFilesDir;
        // Read at the compute renderer's first compile, on the emulator thread, which this runs before
        melonDS::OpenGL::SetShaderCachePath(currentConfiguration->cacheDir.empty() ? std::string() : currentConfiguration->cacheDir + "/compute_programs.bin");
        // The same for the work buffer rooms each game grew to, read when the targets are set up
        melonDS::ComputeWorkRooms::SetPath(currentConfiguration->cacheDir.empty() ? std::string() : currentConfiguration->cacheDir + "/compute_rooms.bin");
#ifdef VKRENDERER_ENABLED
        // And for the pipelines Vulkan compiled, read when its renderer is made
        melonDS::VulkanRenderer::SetPipelineCachePath(currentConfiguration->cacheDir.empty() ? std::string() : currentConfiguration->cacheDir + "/vulkan_pipelines.bin");
#endif

        net = std::make_shared<Net>();
        net->SetDriver(std::make_unique<Net_Slirp>([](const u8* data, int len) {
            net->RXEnqueue(data, len);
        }));
    }

    void setup(EmulatorConfiguration emulatorConfiguration, AndroidCameraHandler* androidCameraHandler, std::shared_ptr<MelonEventMessenger> androidEventMessenger, u32* screenshotBufferPointer, int instanceId)
    {
        // One hold over the configuration and the new instance, so a configuration update can't land between them
        std::lock_guard lock(presentationMutex);
        cameraHandler = androidCameraHandler;
        frontendContext.eventMessenger = androidEventMessenger;
        RetroAchievements::RetroAchievementsManager::EventMessenger = androidEventMessenger;

        // Normally cleanup() destroyed it already; if not, stop audio and destroy with the GL context current.
        if (core)
        {
            cleanupAudio();
            destroyInstance();
        }

        setConfiguration(std::move(emulatorConfiguration));
        auto instanceArgs = BuildArgsFromConfiguration(*currentConfiguration, instanceId);
        if (!instanceArgs.has_value())
        {
            // TODO: Handle this somehow?
            return;
        }
        instance = std::make_shared<MelonInstance>(
            instanceId,
            currentConfiguration,
            std::move(instanceArgs.value()),
            net,
            std::make_unique<ScreenshotRenderer>(screenshotBufferPointer),
            currentConfiguration->consoleType
        );
        core = instance;

        setupAudio(currentConfiguration->audioSettings);
        setAudioActiveInstance(core);
    }

    // GbaCore.cpp can't have these: mGBA's configuration.h has the same include guard as our Configuration.h
    static_assert(GbaCore::AUDIO_RING_FRAMES == AudioDiagnostics::SPU_OUTPUT_BUFFER_FRAMES, "The output callback's fill targets assume the DS ring size");
    static_assert(GbaCore::OUTPUT_SAMPLE_RATE == AudioDiagnostics::SPU_OUTPUT_SAMPLE_RATE, "The output stream runs at the DS output rate");

    bool setupGba(EmulatorConfiguration emulatorConfiguration, std::shared_ptr<MelonEventMessenger> androidEventMessenger, const std::string& romPath, const std::string& savePath, u32* screenshotBufferPointer)
    {
        std::lock_guard lock(presentationMutex);
        // As setup() does for a DS game: the Lua events reach the app through it, the achievement events only through the manager's weak pointer
        frontendContext.eventMessenger = androidEventMessenger;
        RetroAchievements::RetroAchievementsManager::EventMessenger = androidEventMessenger;
        if (core)
        {
            cleanupAudio();
            destroyInstance();
        }

#ifdef MELONADE_DEBUG_TOOLS
        // Before the core is built, so its lines already follow logaserror, as MelonInstance does for a DS game
        DebugProperties::readLogAsError();
#endif

        currentConfiguration = std::make_shared<EmulatorConfiguration>(std::move(emulatorConfiguration));
        frontendContext.internalFilesDir = currentConfiguration->internalFilesDir;
        auto gbaCore = std::make_shared<GbaCore>(screenshotBufferPointer, currentConfiguration->rewindEnabled != 0, currentConfiguration->rewindLengthSeconds,
            currentConfiguration->rewindCaptureSpacingSeconds, frontendContext.eventMessenger);
        gbaCore->setLuaDrawingsInScreenshots(currentConfiguration->luaDrawingsInScreenshots);
        if (!gbaCore->loadRom(romPath, savePath))
            return false;

        core = std::move(gbaCore);
        setupAudio(currentConfiguration->audioSettings);
        setAudioActiveInstance(core);
        return true;
    }

    void setCodeList(std::list<Cheat> cheats)
    {
        // Held for the whole call, so destroyInstance() cannot free the instance under it
        std::lock_guard lock(presentationMutex);
        // Cheats can be updated from a coroutine that runs after the emulator was stopped
        if (instance)
            instance->loadCheats(std::move(cheats));
    }

    void setGbaCheats(std::vector<std::string> codes, u32 romCrc32)
    {
        // Held for the whole call, so destroyInstance() cannot free the core under it
        std::lock_guard lock(presentationMutex);
        // Without the DS instance the core is the GBA one (setupGba())
        if (!core || instance)
            return;

        auto gbaCore = static_cast<GbaCore*>(core.get());
        // A list from a call that outlived its session belongs to another game, so it is dropped
        if (gbaCore->getRomCrc32() != romCrc32)
            return;

        gbaCore->setCheats(std::move(codes));
    }

    std::optional<u32> getGbaRomCrc32()
    {
        std::lock_guard lock(presentationMutex);
        if (!core || instance)
            return std::nullopt;

        return static_cast<GbaCore*>(core.get())->getRomCrc32();
    }

    void setupAchievements(
        std::list<RetroAchievements::RAAchievement> achievements,
        std::list<RetroAchievements::RALeaderboard> leaderboards,
        std::optional<std::string> richPresenceScript
    )
    {
        // Also keeps it from changing the achievement list while getRuntimeAchievements() reads it on another thread
        std::lock_guard lock(presentationMutex);
        if (!core)
            return;

        core->setupAchievements(std::move(achievements), std::move(leaderboards), std::move(richPresenceScript));
    }

    void unloadRetroAchievementsData()
    {
        std::lock_guard lock(presentationMutex);
        if (!core)
            return;

        core->unloadRetroAchievementsData();
    }

    std::string getRichPresenceStatus()
    {
        std::lock_guard lock(presentationMutex);
        if (!core)
            return "";

        return core->getRichPresenceStatus();
    }

    std::vector<RetroAchievements::RARuntimeAchievement> getRuntimeAchievements()
    {
        std::lock_guard lock(presentationMutex);
        if (!core)
            return { };

        return core->getRuntimeAchievements();
    }

    /** Applies only the settings that can change while the game runs. */
    void updateEmulatorConfiguration(std::unique_ptr<EmulatorConfiguration> emulatorConfiguration) {
        // Same lock as setup(), which writes the instance and the configuration
        std::lock_guard lock(presentationMutex);
        // Settings can change after the emulator was stopped, and the next setup() replaces the configuration anyway
        if (!core)
            return;

        std::shared_ptr<EmulatorConfiguration> sharedConfig = std::move(emulatorConfiguration);
        if (instance)
        {
            instance->updateConfiguration(sharedConfig);
        }
        else
        {
            // Without the DS instance the core is the GBA one (setupGba())
            auto* gbaCore = static_cast<GbaCore*>(core.get());
            gbaCore->setRewindSettings(sharedConfig->rewindEnabled != 0, sharedConfig->rewindLengthSeconds, sharedConfig->rewindCaptureSpacingSeconds);
            gbaCore->setLuaDrawingsInScreenshots(sharedConfig->luaDrawingsInScreenshots);
        }
        updateAudioSettings(sharedConfig->audioSettings);

        currentConfiguration = sharedConfig;
    }

    int loadRom(std::string romPath, std::string sramPath, RomGbaSlotConfig* gbaSlotConfig)
    {
        if (!instance->loadRom(std::move(romPath), std::move(sramPath)))
            return 2;

        if (gbaSlotConfig->type == GBA_ROM)
        {
            RomGbaSlotConfigGbaRom* gbaRomConfig = (RomGbaSlotConfigGbaRom*) gbaSlotConfig;
            if (!instance->loadGbaRom(gbaRomConfig->romPath, gbaRomConfig->savePath))
                return 1;
        }
        else if (gbaSlotConfig->type == RUMBLE_PAK)
        {
            instance->loadRumblePak();
        }
        else if (gbaSlotConfig->type == MEMORY_EXPANSION)
        {
            instance->loadGbaMemoryExpansion();
        }
        else if (gbaSlotConfig->type == MOTION_PAK_HOMEBREW)
        {
            instance->loadMotionPakHomebrew();
        }
        else if (gbaSlotConfig->type == MOTION_PAK_RETAIL)
        {
            instance->loadMotionPakRetail();
        }

        return 0;
    }

    int bootFirmware()
    {
        // TODO: Maybe validate BIOS and firmware?
        if (instance->bootFirmware())
            return ROMManager::SUCCESS;
        else
            return ROMManager::FIRMWARE_NOT_BOOTABLE;
    }

    void touchScreen(u16 x, u16 y)
    {
        if (instance)
            instance->touchScreen(x, y);
    }

    void releaseScreen()
    {
        if (instance)
            instance->releaseScreen();
    }

    void pressKey(u32 key)
    {
        if (core)
            core->pressKey(key);
    }

    void releaseKey(u32 key)
    {
        if (core)
            core->releaseKey(key);
    }

    void updateMotionData(float ax, float ay, float az, float rx, float ry, float rz)
    {
        if (instance)
            instance->updateMotionData(ax, ay, az, rx, ry, rz);
    }

    void setWideView(int width, int margin)
    {
        if (instance)
            instance->setWideView(width, margin);
    }

    void setLookBand(int left, int right, int top, int bottom)
    {
        // The render thread sends it while presenting a frame, as getGameScene()
        std::lock_guard lock(presentationMutex);
        if (instance)
            instance->setLookBand({ left, right, top, bottom });
    }

    int getLookLimits()
    {
        std::lock_guard lock(presentationMutex);
        return instance ? instance->getLookLimits() : 0;
    }

    void setGbaWideView(bool enabled, int sideMargin, int rowMargin, int offsetX, int offsetY)
    {
        // The app asks at launch, on a layout change and while the camera moves, any time against the core's end
        std::lock_guard lock(presentationMutex);
        if (!core || instance)
            return;

        static_cast<GbaCore*>(core.get())->setWideView(enabled, sideMargin, rowMargin, offsetX, offsetY);
    }

    std::shared_ptr<BattleNetworkCompanion> getGbaCompanion()
    {
        std::lock_guard lock(presentationMutex);
        if (!core || instance)
            return nullptr;

        return static_cast<GbaCore*>(core.get())->getCompanion();
    }

    void setLuaScripts(std::vector<LuaScriptSource> scripts, std::shared_ptr<const LuaFolderContent> folderContent, bool areStateLoadsAllowed)
    {
        if (core)
            core->getLuaEngine().setScripts(std::move(scripts), std::move(folderContent), areStateLoadsAllowed);
    }

    void disableLuaScript(int scriptId)
    {
        if (core)
            core->getLuaEngine().disableScript(scriptId);
    }

    void enableLuaScript(int scriptId)
    {
        if (core)
            core->getLuaEngine().enableScript(scriptId);
    }

    void restartLuaScript(int scriptId, std::vector<LuaOptionValue> options)
    {
        if (core)
            core->getLuaEngine().restartScript(scriptId, std::move(options));
    }

    void flushLuaStorage()
    {
        if (core)
            core->getLuaEngine().flushStorage();
    }

    void finishRewindScreenshot()
    {
        if (core)
            core->finishRewindScreenshot(true);
    }

    void writePendingGameSave()
    {
        if (core)
            core->writePendingGameSave();
    }

    bool isSaving()
    {
        return core && core->isSaving();
    }

    void setSavesHurriedByPause(bool hurried)
    {
        std::lock_guard lock(presentationMutex);
        if (core)
            core->setSavesHurriedByPause(hurried);
    }

    void savePipelineCache()
    {
        if (instance)
            instance->savePipelineCache();
    }

    void updateLuaSticks(float leftX, float leftY, float rightX, float rightY)
    {
        if (core)
            core->getLuaEngine().updateSticks(leftX, leftY, rightX, rightY);
    }

    void updateWideCamera(float x, float zoom, float y)
    {
        if (instance)
            instance->updateWideCamera(x, zoom, y);
    }

    void start()
    {
        requestAudioRunning(true);
        setupOpenGlContext();
        frontendContext.acquireGlContext = setupOpenGlContext;
        frontendContext.releaseGlContext = cleanupOpenGlContext;

        // After the audio and GL driver threads exist, so they don't inherit the cores
        placeFrameThread(gettid());
        core->start();
    }

    int getTargetFps()
    {
        std::lock_guard lock(presentationMutex);
        return core->getTargetFps();
    }

    int getLinesPerFrame()
    {
        std::lock_guard lock(presentationMutex);
        return core->getLinesPerFrame();
    }

    int64_t getFrameStartLeadNs()
    {
        std::lock_guard lock(presentationMutex);
        return core->getFrameStartLeadNs();
    }

    u32 loop(int64_t presentDueTimeNs)
    {
        runAudioOutputTrimBeforeFrame(*core);
        u32 lines = core->runFrame(presentDueTimeNs);
        runPendingAudioOutputTrim(*core);
        return lines;
    }

    void logDebugFrameState(bool isFastForward, float fps, int64_t lastFrameWorkNs)
    {
        // Called by the emulator thread right after loop(), so the instance is the one that just ran
        if (instance)
            instance->logDebugFrameState(isFastForward, fps, lastFrameWorkNs);
    }

    pid_t getGpu2DThreadId()
    {
        // Same as above: the emulator thread calls it right after loop()
        return instance ? instance->getGpu2DThreadId() : 0;
    }

    pid_t getGlThreadId()
    {
        // Same as above
        return instance ? instance->getGlThreadId() : 0;
    }

    int64_t getFrameWorkNs(int64_t workNs)
    {
        // Same as above
        return instance ? instance->getFrameWorkNs(workNs) : workNs;
    }

#ifdef MELONADE_DEBUG_TOOLS
    void takeCaptureStats(CaptureStats& stats)
    {
        // Same as above
        stats = {};
        if (instance)
            instance->takeCaptureStats(stats);
    }
#endif

    void updateAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady)
    {
        // Same as above
        if (instance)
            instance->updateAdaptive3D(workNs, budgetNs, isSteady);
    }

    void updateDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady)
    {
        // Same as above
        if (instance)
            instance->updateDynamicRes(workNs, budgetNs, isSteady);
    }

    int getAudioOutputBufferFill()
    {
        return core ? core->getAudioOutputBufferFill() : 0;
    }

    Frame* getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs)
    {
        // The caller must keep holding the lock while it uses the frame
        std::lock_guard lock(presentationMutex);
        if (!core)
            return nullptr;

        return core->getPresentationFrame(deadline, vsyncTimeNs, dueToleranceNs, upcomingFrameDueNs);
    }

    uint64_t getNewestFrameSequence()
    {
        std::lock_guard lock(presentationMutex);
        return core ? core->getNewestFrameSequence() : 0;
    }

    bool isSleeping()
    {
        std::lock_guard lock(presentationMutex);
        if (!instance)
            return false;

        return instance->isSleeping();
    }

    int getGameScene()
    {
        // The render thread asks while presenting a frame, which already holds the (recursive) lock
        std::lock_guard lock(presentationMutex);
        if (!core)
            return GameState::Unknown;

        return instance ? instance->pollGameScene() : static_cast<GbaCore*>(core.get())->getWideScene();
    }

    void pause()
    {
        requestAudioRunning(false);
    }

    void syncDateTimeToDevice()
    {
        if (instance)
            instance->syncDateTimeToDevice();
    }

    void resume()
    {
        requestAudioRunning(true);
    }

    void reset()
    {
        core->reset();
    }

    bool saveState(const char* path)
    {
        std::unique_ptr<u8[]> buffer;
        size_t length;
        {
            // Runs on an IO thread, so the emulator can be stopped and the instance destroyed meanwhile
            std::lock_guard lock(presentationMutex);
            if (!core)
                return false;

            // Not zeroed, so only the pages the state writes are touched, as with the DS's own savestate buffer
            size_t maxSize = core->getMaxStateSize();
            buffer.reset(new (std::nothrow) u8[maxSize]);
            length = buffer ? core->serializeState(buffer.get(), maxSize) : 0;
            if (length == 0)
            {
                Platform::Log(Platform::LogLevel::Error, "Failed to create savestate for \"%s\"\n", path);
                return false;
            }
        }

        // Only open the file once the state is ready: opening it truncates the slot, and a failed save must keep the previous state
        Platform::FileHandle* saveStateFile = Platform::OpenFile(path, Platform::FileMode::Write);
        if (!saveStateFile)
            return false;

        if (Platform::FileWrite(buffer.get(), length, 1, saveStateFile) == 0)
        {
            Platform::Log(Platform::Error, "Failed to write %zu-byte savestate to %s\n", length, path);
            Platform::CloseFile(saveStateFile);
            return false;
        }

        Platform::CloseFile(saveStateFile);
        return true;
    }

    bool loadState(const char* path)
    {
        auto saveStateFile = Platform::OpenFile(path, Platform::FileMode::Read);
        if (!saveStateFile)
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to open state file \"%s\"\n", path);
            return false;
        }

        u64 fileLength = Platform::FileLength(saveStateFile);
        size_t maxSize;
        {
            std::lock_guard lock(presentationMutex);
            maxSize = core ? core->getMaxStateFileSize() : 0;
        }
        // Bigger than any state file the running core reads, so not one of its states; compared before a 32-bit size_t could wrap it
        if (fileLength == 0 || fileLength > (u64) maxSize)
        {
            Platform::Log(Platform::LogLevel::Error, "State file \"%s\" has %llu bytes, outside 1 to %zu\n", path, (unsigned long long) fileLength, maxSize);
            Platform::CloseFile(saveStateFile);
            return false;
        }
        size_t size = (size_t) fileLength;

        // Allocate exactly as much memory as we need for the savestate
        std::vector<u8> buffer(size);
        if (Platform::FileRead(buffer.data(), size, 1, saveStateFile) == 0)
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to read %zu-byte state file \"%s\"\n", size, path);
            Platform::CloseFile(saveStateFile);
            return false;
        }
        Platform::CloseFile(saveStateFile);

        // Runs on an IO thread, so keep the lock until the load (and the backup restore if it fails) is done, all on the same core
        std::lock_guard lock(presentationMutex);
        if (!core)
            return false;

        // Either core leaves the game as it was when the load fails; scripts only hear about a load that worked
        if (!core->deserializeState(buffer.data(), size))
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to load state file \"%s\" into emulator\n", path);
            return false;
        }
        return true;
    }

    bool loadRewindState(melonDS::RewindSaveState rewindSaveState)
    {
        if (!core)
            return false;

        // Left as it was on failure by the core, like any load
        bool result = core->loadRewindState(rewindSaveState);
        if (!result)
            Platform::Log(Platform::LogLevel::Error, "Failed to load rewind state");

        return result;
    }

    RewindWindow getRewindWindow()
    {
        // Called from a coroutine that can outlive the emulator
        std::lock_guard lock(presentationMutex);
        if (!core)
            return { };

        return core->getRewindWindow();
    }

    bool takeScreenshot(int& width, int& height)
    {
        if (core)
            return core->takeScreenshot(width, height);

        return false;
    }

    std::shared_ptr<LanSession> getLanSession()
    {
        std::lock_guard lock(presentationMutex);
        return instance ? instance->getLanSession() : nullptr;
    }

    bool isPlayingWithOthers()
    {
        std::lock_guard lock(presentationMutex);
        return core && core->isPlayingWithOthers();
    }

    void closeMultiplayerSession()
    {
        // Outside the lock, as it waits for the other players
        if (auto session = getLanSession())
            session->close();
    }

    void stop()
    {
        core->stop();
        cleanupOpenGlContext();
    }

    void cleanup()
    {
        // Stop audio first, so that the audio callback can't be holding the last reference to the instance and destroy it on its own thread
        cleanupAudio();

        destroyInstance();
        frontendContext.eventMessenger = nullptr;
        setShownScreens(0);
    }

    void destroyInstance()
    {
        if (!core)
            return;

        // Destroy with the GL context current and the render thread woken, so GL objects are really deleted.
        core->abortPresentationWait();
        std::lock_guard lock(presentationMutex);

        bool isContextCurrent = setupOpenGlContext();
        core = nullptr;
        instance = nullptr;
        if (isContextCurrent)
            cleanupOpenGlContext();
    }

    bool setupOpenGlContext()
    {
        if (openGlContext == nullptr)
            return false;

        if (!openGlContext->Use())
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to use OpenGL context");
            return false;
        }

        return true;
    }

    void cleanupOpenGlContext()
    {
        if (openGlContext == nullptr)
            return;

        openGlContext->Release();
    }
}

