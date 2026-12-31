#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <chrono>
#include <filesystem>
#include <GLES3/gl3.h>
#include "Args.h"
#include "CRC32.h"
#include "GPU3D_Compute.h"
#include "Configuration.h"
#include "DSi.h"
#include "DSiSupport.h"
#include "DSi_I2C.h"
#include "DSi_NWifi.h"
#include "GPU3D_OpenGL.h"
#include "GPU3D_Vulkan.h"
#include "FrontendContext.h"
#include "MelonInstance.h"
#include "MelonInstanceInternal.h"
#include "NDS.h"
#include "NDSCart.h"
#include "net/Net_Slirp.h"
#include "Platform.h"
#include "PlatformAndroid.h"
#include "SDCardArgsBuilder.h"
#include "debug/DebugLog.h"
#ifdef _WIN32
// MinGW has neither localtime_r nor timegm (setDateTime, syncDateTimeToDevice)
static std::tm* localtime_r(const std::time_t* time, std::tm* result)
{
    return localtime_s(result, time) == 0 ? result : nullptr;
}
#define timegm _mkgmtime
#endif
#ifdef MELONADE_DEBUG_TOOLS
#include "MelonLog.h"
#include "debug/DebugProperties.h"
#endif

using namespace std;
using namespace melonDS;
using namespace melonDS::Platform;

namespace MelonDSAndroid
{

// GPU::OutputCap: the frames a new need from the frontend has to hold for before the renderer gets it (MelonInstance::updateOutputNeed)
const int OUTPUT_NEED_STABLE_FRAMES = 30;
#ifdef MELONADE_DEBUG_TOOLS
// debug.melonade.onescreen's frame, a GBA screen's size
const int ONE_SCREEN_TEST_WIDTH = 240;
const int ONE_SCREEN_TEST_HEIGHT = 160;
#endif
// The RetroAchievements memory peek for the DS (RetroAchievementsManager::MemoryPeek); [context] is the NDS
static bool peekDsMemory(void* context, unsigned address, unsigned numBytes, unsigned& value)
{
    NDS* nds = (NDS*) context;
    u8* memoryRegion;
    u32 memoryMask;

    // Obtain target region as defined in consoleinfo.c
    unsigned region = address & 0xFF000000;
    switch (region)
    {
        case 0x00000000U: // Main RAM
            memoryRegion = nds->MainRAM;
            memoryMask = nds->MainRAMMask;
            break;
        case 0x01000000U: // Data TCM
            memoryRegion = nds->ARM9.DTCM;
            memoryMask = DTCMPhysicalSize - 1;
            break;
        default:
            return false;
    }

    // Read byte by byte (little-endian) with the mask applied to each byte, so reads never leave the region
    value = 0;
    for (unsigned i = 0; i < numBytes; i++)
        value |= (unsigned) memoryRegion[(address + i) & memoryMask] << (i * 8);

    return true;
}

MelonInstance::MelonInstance(int instanceId, std::shared_ptr<EmulatorConfiguration> configuration, std::unique_ptr<melonDS::NDSArgs> args, std::shared_ptr<Net> net, std::unique_ptr<ScreenshotRenderer> screenshotRenderer, int consoleType) :
    instanceId(instanceId),
    consoleType(consoleType),
    net(net),
    lanSession(std::make_shared<LanSession>([](bool isOn) { frontendContext.eventMessenger->onMultiplayerSessionChanged(isOn); })),
    currentConfiguration(configuration),
    screenshotRenderer(std::move(screenshotRenderer)),
    rewindManager(configuration->rewindEnabled, configuration->rewindLengthSeconds, configuration->rewindCaptureSpacingSeconds, REWIND_BUFFER_SIZE, REWIND_SCREENSHOT_SIZE)
{
#ifdef MELONADE_DEBUG_TOOLS
    // Before the console is built, so its lines already follow logaserror
    DebugProperties::readLogAsError();
#endif

    // Setup always runs the software renderer, and the first frame switches to the chosen one
    currentRenderer = Renderer::Software;
    isRenderConfigurationDirty = true;
    inputMask = 0xFFF;
    frame = 0;
    luaDrawingsInScreenshots = configuration->luaDrawingsInScreenshots;
    wideViewWidth = configuration->wideViewWidth;
    wideViewMargin = configuration->wideViewMargin;
    requestedWideView = packWideView(wideViewWidth, wideViewMargin);
    renderViewWidth = wideViewWidth;
    renderViewMargin = wideViewMargin;

    net->RegisterInstance(instanceId);

    if (consoleType == 1)
    {
        melonDS::DSiArgs &dsiArgs = static_cast<melonDS::DSiArgs &>(*args);
        nds = new DSi(std::move(dsiArgs), this);
    }
    else
    {
        nds = new NDS(std::move(*args), this);
        nds->DoubleARM9Clock = configuration->doubleArm9Clock;
    }

#ifdef MELONADE_DEBUG_TOOLS
    // Read before apply(), which logs the switches read so far
    isOneScreenTestPatternOn = DebugProperties::readBool("onescreen") == 1;
    debugOverrides = DebugProperties::apply(*nds);
    if (isOneScreenTestPatternOn)
        oneScreenTestPattern.resize(ONE_SCREEN_TEST_WIDTH * ONE_SCREEN_TEST_HEIGHT);
#endif

    if (configuration->userInternalFirmwareAndBios)
    {
        std::filesystem::path firmwarePath = frontendContext.internalFilesDir;
        firmwarePath /= "wfcsettings.bin";
        // Settings that are there but can't be read stay as they are, as the game starts without them and would write over them
        std::string settingsPath = firmwarePath.string();
        std::unique_ptr<u8[]> settings;
        u32 settingsLength = 0;
        std::error_code error;
        if (std::filesystem::exists(firmwarePath, error) && !SaveManager::Read(settingsPath, settings, settingsLength))
            settingsPath.clear();
        firmwareSave = std::make_unique<SaveManager>(settingsPath);
    }
    else
    {
        std::string firmwarePathString;
        if (consoleType == 1)
            firmwarePathString = configuration->dsiFirmwarePath;
        else
            firmwarePathString = configuration->dsFirmwarePath;

        firmwareSave = std::make_unique<SaveManager>(firmwarePathString);
    }

    // All instances have a RetroAchievements manager, but only the first instance will actually load achievements
    retroAchievementsManager = std::make_unique<RetroAchievements::RetroAchievementsManager>(peekDsMemory, nds);

    nds->Reset();
    setBatteryLevels();
    setDateTime();
}

MelonInstance::~MelonInstance()
{
    // Normally done in stop(), but the scripts can't outlive the NDS, which their API (and their __gc metamethods) use
    luaEngine.stop();
    frameQueue.clear();
    lanSession->close();
    net->UnregisterInstance(instanceId);
    delete nds;
}

bool MelonInstance::loadRom(std::string romPath, std::string sramPath)
{
    unique_ptr<u8[]> romData;
    unique_ptr<u8[]> sramData;
    u32 romFileLength = 0;
    u32 sramFileLength = 0;

    // ROM file loading
    Platform::FileHandle* romFile = Platform::OpenFile(romPath, FileMode::Read);
    if (!romFile)
        return false;

    u64 length = Platform::FileLength(romFile);
    if (length > 0x40000000)
    {
        Platform::CloseFile(romFile);
        return false;
    }

    romFileLength = (u32) length;
    Platform::FileRewind(romFile);
    romData = make_unique<u8[]>(romFileLength);
    size_t nread = Platform::FileRead(romData.get(), (size_t) romFileLength, 1, romFile);
    Platform::CloseFile(romFile);
    if (nread != 1)
    {
        return false;
    }

    // SRAM file loading
    if (!SaveManager::Read(sramPath, sramData, sramFileLength) || !Platform::CheckFileWritable(sramPath))
        return false;

    // The CRC of the whole file identifies the dump, but it takes a moment for big ROMs, so it's only worked out for the debug log
    hasRomCrc32 = DebugLog::isEnabled();
    romCrc32 = hasRomCrc32 ? CRC32(romData.get(), (int) romFileLength) : 0;

    NDSCart::NDSCartArgs cartargs{
        // No DLDI SD card: the app never turns one on (MelonDSAndroidConfiguration)
        .SDCard = std::nullopt,
        .SRAM = std::move(sramData),
        .SRAMLength = sramFileLength,
    };

    auto cart = NDSCart::ParseROM(std::move(romData), romFileLength, this, std::move(cartargs));
    if (!cart)
    {
        return false;
    }

    nds->SetNDSCart(std::move(cart));
    ndsSave = std::make_unique<SaveManager>(sramPath);
    // The field read's tables know a few Pokemon carts by their header (and one hack by its ARM9)
    auto loadedCart = nds->NDSCartSlot.GetCart();
    gameState.setCart(loadedCart ? loadedCart->GetROM() : nullptr, loadedCart ? loadedCart->GetROMLength() : 0);
    battleNetworkMap.setCart(loadedCart ? loadedCart->GetROM() : nullptr, loadedCart ? loadedCart->GetROMLength() : 0);
    kirbyMap.setCart(loadedCart ? loadedCart->GetROM() : nullptr, loadedCart ? loadedCart->GetROMLength() : 0);
    wideCulling.setCart(loadedCart ? loadedCart->GetROM() : nullptr, loadedCart ? loadedCart->GetROMLength() : 0);

    return true;
}

bool MelonInstance::loadGbaRom(std::string romPath, std::string sramPath)
{
    unique_ptr<u8[]> romData;
    unique_ptr<u8[]> sramData = nullptr;
    u32 romFileLength = 0;
    u32 sramFileLength = 0;

    // ROM file loading
    Platform::FileHandle* romFile = Platform::OpenFile(romPath, FileMode::Read);
    if (!romFile)
        return false;

    u64 length = Platform::FileLength(romFile);
    if (length > 0x40000000)
    {
        Platform::CloseFile(romFile);
        return false;
    }

    romFileLength = length;
    Platform::FileRewind(romFile);
    romData = make_unique<u8[]>(romFileLength);
    size_t nread = Platform::FileRead(romData.get(), (size_t) romFileLength, 1, romFile);
    Platform::CloseFile(romFile);
    if (nread != 1)
    {
        return false;
    }

    if (!SaveManager::Read(sramPath, sramData, sramFileLength) || !Platform::CheckFileWritable(sramPath))
        return false;

    auto cart = GBACart::ParseROM(std::move(romData), romFileLength, std::move(sramData), sramFileLength, this);
    if (!cart)
    {
        return false;
    }

    nds->SetGBACart(std::move(cart));
    gbaSave = std::make_unique<SaveManager>(sramPath);

    return true;
}

void MelonInstance::loadRumblePak()
{
    auto rumblePakCart = GBACart::LoadAddon(GBAAddon_RumblePak, this);
    nds->SetGBACart(std::move(rumblePakCart));
}

void MelonInstance::loadGbaMemoryExpansion()
{
    auto memoryExpansionCart = GBACart::LoadAddon(GBAAddon_RAMExpansion, this);
    nds->SetGBACart(std::move(memoryExpansionCart));
}

void MelonInstance::loadMotionPakHomebrew()
{
    auto motionPakCart = GBACart::LoadAddon(GBAAddon_MotionPakHomebrew, this);
    nds->SetGBACart(std::move(motionPakCart));
}

void MelonInstance::loadMotionPakRetail()
{
    auto motionPakCart = GBACart::LoadAddon(GBAAddon_MotionPakRetail, this);
    nds->SetGBACart(std::move(motionPakCart));
}

bool MelonInstance::bootFirmware()
{
    if (nds->NeedsDirectBoot())
        return false;

    return true;
}

void MelonInstance::start()
{
    auto cart = nds->NDSCartSlot.GetCart();
    if (nds->ConsoleType == 1 && cart != nullptr && cart->GetHeader().IsDSiWare() && !loadConfiguration(currentConfiguration)->showBootScreen)
    {
        auto dsi = (DSi*) nds;
        DSiSupport::SetupDSiDirectBoot(dsi);
    }
    else if (!loadConfiguration(currentConfiguration)->showBootScreen || nds->NeedsDirectBoot())
    {
        // This seems to be unused, but it's required
        std::string romName;
        nds->SetupDirectBoot(romName);
    }
    nds->Start();

    screenshotRenderer->init();
    luaEngine.start(this, frontendContext.eventMessenger);

    if (DebugLog::isEnabled()) [[unlikely]]
        DebugLog::logGameStart(*nds, "start", hasRomCrc32, romCrc32);
}

void MelonInstance::reset()
{
    nds->Reset();
    // The core's reset turns the wifi off without a word
    lanSession->end();
    setBatteryLevels();
    setDateTime();

    // If there is a cart inserted, check if direct boot is required
    if (nds->GetNDSCart())
    {
        if (!loadConfiguration(currentConfiguration)->showBootScreen || nds->NeedsDirectBoot())
        {
            // This seems to be unused, but it's required
            std::string romName;
            nds->SetupDirectBoot(romName);
        }
    }

    rewindManager.Reset();
    retroAchievementsManager->Reset();
    gameState.reset();
    screenshotDeferredForFullFrame = false;
    // The auto mode starts over at full rate; a forced divisor stays
    adaptive3DController.reset();
    if (adaptive3DMode == 1)
        nds->GPU.Adaptive3D = 1;
    nds->Start();
    // The emulator thread is parked, so the scripts are reloaded before the next frame instead
    luaEngine.notifyReset();

    if (DebugLog::isEnabled()) [[unlikely]]
        DebugLog::logGameStart(*nds, "reset", hasRomCrc32, romCrc32);
}

u32 MelonInstance::runFrame(int64_t presentDueTimeNs)
{
#ifdef MELONADE_DEBUG_TOOLS
    if (isOneScreenTestPatternOn) [[unlikely]]
        return runOneScreenTestPatternFrame(presentDueTimeNs);
#endif
    if (hasLostGlContext) [[unlikely]]
        return LINES_PER_FRAME;

    auto frameStart = std::chrono::steady_clock::now();
    lanSession->process();
    u32 requestedView = requestedWideView.load(std::memory_order_relaxed);
    wideViewWidth = (int) (requestedView & 0xFFFF);
    wideViewMargin = (int) (requestedView >> 16);
    checkVulkanFailure();
    updateLookView();
    updateSunGuard();
    updateRenderView();

    // Cleared first, so a configuration that arrives during updateRenderer() is applied on the next frame
    bool isRendererUpdateDue = isRenderConfigurationDirty.exchange(false);
    if (isRendererUpdateDue || hasLuaChangedGlThread())
    {
        auto start = std::chrono::steady_clock::now();
        stopGlThread();
        if (isRendererUpdateDue && !hasLostGlContext)
            updateRenderer();
        if (!hasLostGlContext)
            startGlThread();
        if (hasLostGlContext) [[unlikely]]
        {
            // The app's stop for an internal error, as nothing can be drawn anymore
            Platform::SignalStop(Platform::StopReason::BadExceptionRegion, nullptr);
            return LINES_PER_FRAME;
        }
        // A scale change from dynamic resolution, timed for the DYNRES line
        if (isDynResSwitchPending) [[unlikely]]
        {
            isDynResSwitchPending = false;
            int64_t switchNs = std::chrono::nanoseconds(std::chrono::steady_clock::now() - start).count();
            dynResMaxSwitchNs = std::max(dynResMaxSwitchNs, switchNs);
        }
    }
    // Read once, as it can change on another thread and a frame with depth has to be a synced one
    bool isDepthWanted = isFrameDepthWanted();
    if (glThread) [[unlikely]]
        glThread->SetSync(needsGlThreadSync(isDepthWanted));
    // Runs after updateRenderer() and before SetOutputNeed, because the output cap follows the shadow.
    applyShadow2DMode();
    wideCulling.apply(nds);

    if (rewindManager.HasPendingSettings()) [[unlikely]]
        applyRewindSettings();
    if (hasPendingCheats.load(std::memory_order_acquire)) [[unlikely]]
        applyPendingCheats();

    updateOutputNeed();

    FrameSize frameSize = getFrameSize();
    postGl([this, frameSize, isDepthWanted]() { renderFrame = beginFrame(frameSize, isDepthWanted); });

    [[unlikely]] if (nds->GPU.GetRenderer3D().NeedsShaderCompile())
    {
        // Compile all required shaders at once
        do
        {
            int currentShader;
            int shadersCount;
            nds->GPU.GetRenderer3D().ShaderCompileStep(currentShader, shadersCount);
        }
        while (nds->GPU.GetRenderer3D().NeedsShaderCompile());
    }

    bool isRendererAccelerated = nds->GPU.GetRenderer3D().Accelerated;
    // The compositor buffer the frame's texture is given to
    int outputBuffer = nds->GPU.FrontBuffer ? 0 : 1;
    if (isRendererAccelerated)
        postGl([this, outputBuffer]() { setRendererInputs(renderFrame, outputBuffer); });

    bool hasLuaFrameRun = false;
    if (luaEngine.isActive() || isLuaInputActive) [[unlikely]]
    {
        // A script that starts here shares its drawings and requests with the jobs from now on
        if (glThread)
            glThread->SetSync(true);
        hasLuaFrameRun = runLuaFrame();
        // From a script's first frame on, and after a change of the renderer; what the script asked for is drawn from the next frame on
        if (luaEngine.isAnyScriptRunning())
            prepareDepthEffects();
    }

    // GPU::Comp1x: the compositor only draws a screen at 1x when every surface can show it (the render thread's last word on it)
    nds->GPU.Comp1xFrontend = MelonDSAndroid::areHalvesAt1xSupported();
    bool needsFullFrame = screenshotRenderer->isScreenshotPending() || rewindManager.ShouldCaptureState(frame + 1);
    int frontendShown = MelonDSAndroid::getShownScreens();
    bool restoreCompShownHalves = false;
    int savedCompShownHalves = nds->GPU.CompShownHalves;
    if (frontendShown != 0)
        nds->GPU.CompShownHalves = needsFullFrame ? 3 : (frontendShown & 3);
    else if (needsFullFrame)
    {
        nds->GPU.CompShownHalves = 3;
        restoreCompShownHalves = true;
    }
    u32 nLines = nds->RunFrame();
    // A DSi game has a wifi module of its own, besides the DS's
    bool isOnline = nds->Wifi.IsOnline() || (nds->ConsoleType == 1 && static_cast<DSi*>(nds)->SDIO.GetNWifi().IsOnline());
    isDsOnline.store(isOnline, std::memory_order_relaxed);
    if (bool isPlaying = isPlayingWithOthers(); isPlaying != wasPlayingWithOthers)
    {
        wasPlayingWithOthers = isPlaying;
        frontendContext.eventMessenger->onPlayingWithOthersChanged(isPlaying);
    }
    if (restoreCompShownHalves)
        nds->GPU.CompShownHalves = savedCompShownHalves;
    retroAchievementsManager->FrameUpdate();
    // Returns at once for a game the field read doesn't know, or one nothing asked about
    gameState.update(nds);

    // on_frame_end() also draws Lua drawings; a stopping script's drawings are left out so the overlay empties.
    if (hasLuaFrameRun) [[unlikely]]
        luaEngine.endFrame();

    bool isSleeping = endFrame(isRendererAccelerated, outputBuffer, presentDueTimeNs, frameStart);

    if (ndsSave)
        ndsSave->CheckFlush();

    if (gbaSave)
        gbaSave->CheckFlush();

    if (firmwareSave)
        firmwareSave->CheckFlush();

    frame++;
    // The last capture's screenshot, once the GPU has it; with the OpenGL thread the next capture or a pause fetches it, as asking waits for the jobs
    if (!glThread && screenshotRenderer->isScreenshotReadbackPending()) [[unlikely]]
        finishRewindScreenshot(false);
    rewindManager.PrepareNextRewindSaveState();

    captureFrame(isSleeping, isRendererAccelerated);

    return nLines;
}

void MelonInstance::updateOutputNeed()
{
    // The screens' size counts only once it held for a while, so fold, rotation or layout changes resize once.
    int frontendOutputNeed = MelonDSAndroid::getOutputScaleNeed();
    bool frontendDeband = MelonDSAndroid::getOutputDeband();
    // Each change logs a line (debug), so a frontend that flips between two values shows up as a run of them with no "accepted"
    if (frontendOutputNeed != pendingOutputScaleNeed || frontendDeband != pendingOutputDeband)
    {
        LOG_INFO(LOG_TAG_DEBUG, "OUTCAP: frontend need %d deband %d pending (was %d deband %d, accepted %d deband %d)", frontendOutputNeed,
                 frontendDeband, pendingOutputScaleNeed, pendingOutputDeband, outputScaleNeed, outputDeband);
        pendingOutputScaleNeed = frontendOutputNeed;
        pendingOutputDeband = frontendDeband;
        pendingOutputScaleNeedFrames = 0;
    }
    else if ((pendingOutputScaleNeed != outputScaleNeed || pendingOutputDeband != outputDeband)
             && ++pendingOutputScaleNeedFrames >= OUTPUT_NEED_STABLE_FRAMES)
    {
        LOG_INFO(LOG_TAG_DEBUG, "OUTCAP: frontend need %d deband %d accepted after %d frames (was %d deband %d)", pendingOutputScaleNeed,
                 pendingOutputDeband, pendingOutputScaleNeedFrames, outputScaleNeed, outputDeband);
        outputScaleNeed = pendingOutputScaleNeed;
        outputDeband = pendingOutputDeband;
    }
    // Before the renderers' SetOutputNeed, which re-asks the scale when it changes what the cap may pick
    nds->GPU.OutputCapDeband = outputDeband;
}

MelonInstance::FrameSize MelonInstance::getFrameSize()
{
    int screenWidth;
    // The whole frame's height: the top half (192 + 2 * margin rows), the 2 row gap and the bottom screen's 192, at the frame's scale.
    int frameHeight;
    // In DS pixels, with the 256 wide bottom screen centered under it between black bars when this is wider
    int topScreenWidth = 256;
    // The WideMelon camera's rows above and below the top screen's 192, in DS pixels (always 0 on Software)
    int topScreenMargin = 0;
    // The sun's guard band in both of those (OpenGL and Vulkan only), and how far off center the camera's view is
    FrameCrop topScreenCrop {};
    if (currentRenderer == Renderer::OpenGl)
    {
        auto& glRenderer = static_cast<GLRenderer &>(nds->GPU.GetRenderer3D());
        // After updateRenderer(), which sets what the cap depends on; only a change reaches the compositor, and the 3D keeps its scale
        glRenderer.SetOutputNeed(nds->GPU, outputScaleNeed);
        // The compositor's, which the frame is drawn at: below the 3D's while GPU::OutputCap caps it
        int scale = glRenderer.GetOutputScale();
        // The width the compositor draws this frame at, which can lag behind the requested one
        topScreenWidth = glRenderer.GetOutputWidth();
        // Lags like the width, along with the compositor's layout
        topScreenMargin = glRenderer.GetOutputMargin();
        // And so the guard band in them is the one that view was asked with
        topScreenCrop = getFrameCrop();
        screenWidth = topScreenWidth * scale;
        frameHeight = (192 + 2 * topScreenMargin + 2 + 192) * scale;
    }
    else if (currentRenderer == Renderer::Compute)
    {
        auto& computeRenderer = static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D());
        computeRenderer.SetOutputNeed(nds->GPU, outputScaleNeed);
        // Use the renderer's scale, not the setting's, since it drops to the largest scale the GPU allows.
        int scale = computeRenderer.GetOutputScale();
        // Same as OpenGL, the compositor's width can lag behind the requested one
        topScreenWidth = computeRenderer.GetOutputWidth();
        topScreenMargin = computeRenderer.GetOutputMargin();
        topScreenCrop = getFrameCrop();
        screenWidth = topScreenWidth * scale;
        frameHeight = (192 + 2 * topScreenMargin + 2 + 192) * scale;
    }
#ifdef VKRENDERER_ENABLED
    else if (currentRenderer == Renderer::Vulkan)
    {
        // As OpenGL
        auto& vulkanRenderer = static_cast<VulkanRenderer&>(nds->GPU.GetRenderer3D());
        vulkanRenderer.SetOutputNeed(nds->GPU, outputScaleNeed);
        int scale = vulkanRenderer.GetOutputScale();
        topScreenWidth = vulkanRenderer.GetOutputWidth();
        topScreenMargin = vulkanRenderer.GetOutputMargin();
        topScreenCrop = getFrameCrop();
        screenWidth = topScreenWidth * scale;
        frameHeight = (192 + 2 * topScreenMargin + 2 + 192) * scale;
    }
#endif
    else
    {
        screenWidth = 256;
        frameHeight = 192 + 2 + 192;
    }
    return FrameSize { screenWidth, frameHeight, topScreenWidth, topScreenMargin, topScreenCrop.guard, topScreenCrop.offsetX, topScreenCrop.offsetY };
}

bool MelonInstance::isFrameDepthWanted()
{
    // Depth effects need the top half's depth, which only OpenGL and Vulkan provide; script requests lag one frame.
    bool canGiveDepth = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Vulkan;
    return canGiveDepth && (isFrontendDepthWanted.load(std::memory_order_relaxed) || luaEngine.wantsDepth());
}

void MelonInstance::prepareDepthEffects()
{
    runGl(GLThread::Reason_Target, [this]()
    {
        auto start = std::chrono::steady_clock::now();
        if (!nds->GPU.GetRenderer3D().PrepareDepthEffects()) [[likely]]
            return;
        double buildMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        LOG_INFO(LOG_TAG_DEBUG, "EFFECTBUILD: the core's depth effect programs, %.1f ms", buildMs);
    });
}

Frame* MelonInstance::beginFrame(const FrameSize& frameSize, bool isDepthWanted)
{
    // The top half's rows of the frame's (192 + 2 * margin + 2 + 192) * scale
    int depthRows = isDepthWanted ? frameSize.height / (386 + 2 * frameSize.topScreenMargin) * (192 + 2 * frameSize.topScreenMargin) : 0;
    Frame* renderFrame = frameQueue.beginRenderFrame(frameSize.width, frameSize.height, depthRows);
    renderFrame->topScreenWidth = frameSize.topScreenWidth;
    renderFrame->topScreenMargin = frameSize.topScreenMargin;
    renderFrame->topScreenGuard = frameSize.topScreenGuard;
    renderFrame->viewOffsetX = frameSize.viewOffsetX;
    renderFrame->viewOffsetY = frameSize.viewOffsetY;
    renderFrame->oneScreenHeight = 0;
    return renderFrame;
}

void MelonInstance::setRendererInputs(Frame* renderFrame, int outputBuffer)
{
    nds->GPU.GetRenderer3D().SetOutputTexture(outputBuffer, renderFrame->frameTexture);
    // 0 when none is wanted, which tells the renderer to keep no depth
    nds->GPU.GetRenderer3D().SetOutputDepthTexture(outputBuffer, renderFrame->depthTexture);
    // Sun shadows go into the depth flags, from the newest script request else the frontend; lags one frame.
    SunShadows sun = luaEngine.sunShadows();
    nds->GPU.GetRenderer3D().SetSunShadows(sun.On ? sun : frontendSun);
    // And the textures it leaves out, the same way
    const std::vector<u32>& hidden = luaEngine.hiddenTextures().empty() ? frontendHiddenTextures : luaEngine.hiddenTextures();
    nds->GPU.GetRenderer3D().SetHiddenTextures(hidden.data(), (u32) hidden.size());
    // And the ones it flags as lights
    const std::vector<u32>& lights = luaEngine.lightTextures().empty() ? frontendLightTextures : luaEngine.lightTextures();
    nds->GPU.GetRenderer3D().SetLightTextures(lights.data(), (u32) lights.size());
    // And the ones the depth hands over as 2D
    const std::vector<u32>& ui = luaEngine.uiTextures().empty() ? frontendUiTextures : luaEngine.uiTextures();
    nds->GPU.GetRenderer3D().SetUiTextures(ui.data(), (u32) ui.size());
    // And the ones the depth of field focuses on
    const std::vector<u32>& focus = luaEngine.focusTextures().empty() ? frontendFocusTextures : luaEngine.focusTextures();
    nds->GPU.GetRenderer3D().SetFocusTextures(focus.data(), (u32) focus.size());
}

void MelonInstance::setFrameOutputLayout(Frame* renderFrame, bool isRendererAccelerated, int outputBuffer, bool hasMapWings)
{
    if (!isRendererAccelerated)
    {
        int frontbuf = nds->GPU.FrontBuffer;
        if (nds->GPU.Framebuffer[frontbuf][0] && nds->GPU.Framebuffer[frontbuf][1])
        {
            glBindTexture(GL_TEXTURE_2D, renderFrame->frameTexture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, nds->GPU.Framebuffer[frontbuf][0].get());
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 192 + 2, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, nds->GPU.Framebuffer[frontbuf][1].get());
            glBindTexture(GL_TEXTURE_2D, 0);
            renderFrame->setFlat();
        }
    }
    else
    {
        // Use the compositor's texture and layout only if it drew this frame.
        OutputLayout outputLayout;
        if (nds->GPU.GetRenderer3D().TakeOutputLayout(outputBuffer, outputLayout))
        {
            renderFrame->halvesAt1x = outputLayout.HalvesAt1x;
            renderFrame->drawnHalves = outputLayout.DrawnHalves;
            renderFrame->pictureIds = outputLayout.PictureIds;
            renderFrame->scaleAt1x = outputLayout.Scale;
            renderFrame->halfScaleAt1x = outputLayout.HalfScale;
            renderFrame->topWingLines = hasMapWings ? WideMelon::NativeHeight : outputLayout.TopWingLines;
            renderFrame->hasDepth = outputLayout.HasDepth && renderFrame->depthTexture != 0;
            renderFrame->isDepthPending = outputLayout.DepthPending;
            renderFrame->depthProjection = outputLayout.Camera.Proj;
            renderFrame->depthViewport = outputLayout.Camera.Viewport;
            renderFrame->depthCameraValid = renderFrame->hasDepth && outputLayout.Camera.Valid;
            renderFrame->depthFocus = updateDepthFocus(outputLayout.Camera);
            if (!renderFrame->hasDepth)
                renderFrame->depthFocus = NO_DEPTH_FOCUS;
            // The sun guard band's sides go by the last scene with a camera, as one without (a W-buffered menu, say) tells nothing
            if (renderFrame->depthCameraValid)
            {
                sunCameraProjection = outputLayout.Camera.Proj;
                sunCameraViewport = outputLayout.Camera.Viewport;
                hasSunCamera = true;
            }
        }
    }
}

bool MelonInstance::endFrame(bool isRendererAccelerated, int outputBuffer, int64_t presentDueTimeNs, std::chrono::steady_clock::time_point frameStart)
{
    bool isSleeping = nds->CPUStop & CPUStop_Sleep;
    sleeping.store(isSleeping, std::memory_order_relaxed);
    // Read here, as the next frame can start before the job below runs
    const bool hasMapWings = wideMapLimits.has_value();
    if (!glThread) [[likely]]
    {
        setFrameOutputLayout(renderFrame, isRendererAccelerated, outputBuffer, hasMapWings);
        pushFrame(renderFrame, isSleeping, presentDueTimeNs);
        return isSleeping;
    }

    // At most one frame waits to be pushed, so the presenter knows its due time
    glThread->WaitFor(GLThread::Reason_Frontend, glFrameEndTicket);
    frameQueue.announceFrame(presentDueTimeNs);
    glFrameEndTicket = glThread->PostFrameEnd([this, isRendererAccelerated, outputBuffer, hasMapWings, isSleeping, presentDueTimeNs, frameStart]()
    {
        setFrameOutputLayout(renderFrame, isRendererAccelerated, outputBuffer, hasMapWings);
        pushFrame(renderFrame, isSleeping, presentDueTimeNs);
        glFrameWorkNs.store(std::chrono::nanoseconds(std::chrono::steady_clock::now() - frameStart).count(), std::memory_order_relaxed);
    });
    return isSleeping;
}

void MelonInstance::pushFrame(Frame* renderFrame, bool isSleeping, int64_t presentDueTimeNs)
{
    // Lua drawings, before the fence so they're presented with this frame.
    const LuaOverlay& luaOverlay = luaEngine.getOverlay();
    if (luaOverlay.hasDrawings() || renderFrame->overlayTexture) [[unlikely]]
    {
        TextureRows overlayRows[2] = {
            { luaOverlay.getRowStart(LuaOverlay::Top), luaOverlay.getRowEnd(LuaOverlay::Top) },
            { luaOverlay.getRowStart(LuaOverlay::Bottom), luaOverlay.getRowEnd(LuaOverlay::Bottom) },
        };
        frameQueue.updateOverlay(renderFrame, luaOverlay.getPixels(), LuaOverlay::kWidth, LuaOverlay::kHeight, overlayRows);
    }

    if (!isSleeping) [[likely]]
    {
        frameQueue.finishRenderFrame(renderFrame, presentDueTimeNs);
    }
    else
    {
        frameQueue.discardRenderedFrame(renderFrame);
    }
}

void MelonInstance::takeGlContextBack()
{
    hasLostGlContext = !frontendContext.acquireGlContext();
    if (hasLostGlContext)
        LOG_ERROR(LOG_TAG_DEBUG, "The emulator thread couldn't take the OpenGL context back");
}

void MelonInstance::startGlThread()
{
    // The desktop keeps its context
    if (!frontendContext.acquireGlContext)
        return;

    // On by default on the Shield TV only, as phones didn't gain from it
    const char* gpuName = (const char*) glGetString(GL_RENDERER);
    bool isWanted = gpuName && strstr(gpuName, "Tegra");
#ifdef MELONADE_DEBUG_OVERRIDES
    if (debugOverrides.glThread >= 0)
        isWanted = debugOverrides.glThread == 1;
#endif
    // Adaptive 3D decides in the render what the emulator thread asks about in the same frame
    const char* unsupported = currentRenderer != Renderer::OpenGl ? "the renderer isn't OpenGL"
        : !isWanted ? "it's off"
        : adaptive3DMode != 0 ? "adaptive 3D is on" : nullptr;
    // A script's frames wait for each job, which is slower than direct calls
    isGlThreadOffForLua = !unsupported && luaEngine.isAnyScriptRunning();
    if (isGlThreadOffForLua)
        unsupported = "a Lua script is active";
    if (!unsupported)
    {
        frontendContext.releaseGlContext();
        glThread = std::make_unique<GLThread>(frontendContext.acquireGlContext, frontendContext.releaseGlContext);
        if (!glThread->Start())
        {
            glThread = nullptr;
            takeGlContextBack();
            unsupported = "it didn't start";
        }
    }
    if (unsupported)
    {
        LOG_INFO(LOG_TAG_DEBUG, "GLTHREAD inactive: %s", unsupported);
        return;
    }
    glFrameEndTicket = 0;
    glFrameWorkNs = 0;
    nds->GPU.SetGLThread(glThread.get());
    LOG_INFO(LOG_TAG_DEBUG, "GLTHREAD active");
}

void MelonInstance::stopGlThread()
{
    if (!glThread) [[likely]]
        return;
    glThread->Stop();
    takeGlContextBack();
    nds->GPU.SetGLThread(nullptr);
    glThread = nullptr;
}

bool MelonInstance::hasLuaChangedGlThread() const
{
    return luaEngine.isAnyScriptRunning() ? glThread != nullptr : isGlThreadOffForLua;
}

bool MelonInstance::needsGlThreadSync(bool isDepthWanted)
{
    // CapReads: the core's capture read log, which both threads count in
    return luaEngine.isActive() || isLuaInputActive || luaEngine.getOverlay().hasDrawings() || isDepthWanted
        || luaEngine.sunShadows().On || frontendSun.On
        || !luaEngine.hiddenTextures().empty() || !frontendHiddenTextures.empty() || !luaEngine.lightTextures().empty() || !frontendLightTextures.empty()
        || !luaEngine.uiTextures().empty() || !frontendUiTextures.empty() || !luaEngine.focusTextures().empty() || !frontendFocusTextures.empty()
        || nds->GPU.CapReads;
}

void MelonInstance::captureFrame(bool isSleeping, bool isRendererAccelerated)
{
    const LuaOverlay& luaOverlay = luaEngine.getOverlay();
    bool needsRewindCapture = rewindManager.ShouldCaptureState(frame);
    bool needsScreenshot = screenshotRenderer->isScreenshotPending();
    if (glThread && (needsRewindCapture || needsScreenshot)) [[unlikely]]
        glThread->Wait(GLThread::Reason_Frontend);
    // A screenshot taken mid-frame while a hidden half was skipped waits one frame (once, never in DS sleep) so both halves get drawn.
    if (needsScreenshot && !isSleeping && isRendererAccelerated && (renderFrame->drawnHalves & 3) != 3 && !screenshotDeferredForFullFrame)
    {
        screenshotDeferredForFullFrame = true;
        needsScreenshot = false;
    }
    else if (needsScreenshot)
    {
        screenshotDeferredForFullFrame = false;
    }

#ifdef MELONADE_DEBUG_TOOLS
    auto captureStart = std::chrono::steady_clock::now();
#endif
    if (needsRewindCapture || needsScreenshot) [[unlikely]]
    {
        // The overlay only has drawings while a script runs
        const LuaOverlay* screenshotOverlay = luaDrawingsInScreenshots.load(std::memory_order_relaxed) && luaOverlay.hasDrawings() ? &luaOverlay : nullptr;
        // The last capture's screenshot came in long ago, unless the GPU is very far behind
        if (needsRewindCapture)
            finishRewindScreenshot(true);

        // A rewind capture doesn't wait for the GPU, but a player's screenshot does.
        runGl(GLThread::Reason_Frontend, [&]()
        {
            if (needsScreenshot)
                screenshotRenderer->renderScreenshot(&nds->GPU, currentRenderer, renderFrame, screenshotOverlay);
            else
                screenshotRenderer->startScreenshotReadback(&nds->GPU, currentRenderer, renderFrame, screenshotOverlay);
        });
    }

    auto nextRewindState = needsRewindCapture ? rewindManager.GetNextRewindSaveState(frame) : nullptr;
    if (nextRewindState)
    {
        saveRewindState(nextRewindState);
#ifdef MELONADE_DEBUG_TOOLS
        // Mostly the core's savestate copy (~20 MB in DSi mode)
        double captureMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - captureStart).count();
        LOG_INFO_QUEUED(LOG_TAG_DEBUG, "REWIND frame=%d capture_ms=%.3f size=%u", frame, captureMs, nextRewindState->bufferContentSize);
#endif
    }
}

#ifdef MELONADE_DEBUG_TOOLS
// Color bars over a gray band with a marker that moves one pixel a frame, a black notch top left and an orange 1-pixel border
static void fillOneScreenTestPattern(u32* pixels, int width, int height, int frame)
{
    static const u32 BARS[] = { 0xFFFFFFFF, 0xFFFFFF00, 0xFF00FFFF, 0xFF00FF00, 0xFFFF00FF, 0xFFFF0000, 0xFF0000FF, 0xFF000000 };
    const int barRows = height * 5 / 8;
    const int barWidth = width / 8;
    const int markerSize = 8;
    const int markerX = 1 + frame % (width - 2 - markerSize);
    const int markerY = barRows + (height - barRows - markerSize) / 2;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            u32 color = y < barRows ? BARS[std::min(x / barWidth, 7)] : 0xFF404040;
            if (x >= 4 && x < 14 && y >= 4 && y < 14)
                color = 0xFF000000;
            if (x >= markerX && x < markerX + markerSize && y >= markerY && y < markerY + markerSize)
                color = 0xFFFFFFFF;
            if (x == 0 || y == 0 || x == width - 1 || y == height - 1)
                color = 0xFFFF8000;
            pixels[y * width + x] = color;
        }
    }
}

u32 MelonInstance::runOneScreenTestPatternFrame(int64_t presentDueTimeNs)
{
    Frame* renderFrame = frameQueue.beginRenderFrame(ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT, 0);
    renderFrame->topScreenWidth = ONE_SCREEN_TEST_WIDTH;
    renderFrame->topScreenMargin = 0;
    renderFrame->topScreenGuard = {};
    renderFrame->oneScreenHeight = ONE_SCREEN_TEST_HEIGHT;
    renderFrame->overlayRows[0] = {};
    renderFrame->overlayRows[1] = {};
    renderFrame->setFlat();

    fillOneScreenTestPattern(oneScreenTestPattern.data(), ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT, frame);
    glBindTexture(GL_TEXTURE_2D, renderFrame->frameTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, oneScreenTestPattern.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    frameQueue.finishRenderFrame(renderFrame, presentDueTimeNs);
    frame++;

    // A save state's screenshot; rewind captures don't run, as the DS doesn't
    if (screenshotRenderer->isScreenshotPending())
        screenshotRenderer->renderScreenshot(&nds->GPU, currentRenderer, renderFrame, nullptr);
    return LINES_PER_FRAME;
}
#endif

void MelonInstance::stop()
{
    // First, as queued jobs read the scripts' requests and drawings
    stopGlThread();
    luaEngine.stop();

    // Keep the manager until the instance is destroyed, because other threads use it under presentationMutex.
    screenshotRenderer->cleanup();

    // Freed on this thread, which used it: NVIDIA never gives back the buffers of the last dispatch when another thread deletes them
    if (currentRenderer != Renderer::Software)
    {
        nds->GPU.SetRenderer3D(nullptr);
        currentRenderer = Renderer::Software;
    }
}

void MelonInstance::updateMotionData(float ax, float ay, float az, float rx, float ry, float rz)
{
    motionData[MotionQueryType::MotionAccelerationX].store(ax, std::memory_order_relaxed);
    motionData[MotionQueryType::MotionAccelerationY].store(ay, std::memory_order_relaxed);
    motionData[MotionQueryType::MotionAccelerationZ].store(az, std::memory_order_relaxed);
    motionData[MotionQueryType::MotionRotationX].store(rx, std::memory_order_relaxed);
    motionData[MotionQueryType::MotionRotationY].store(ry, std::memory_order_relaxed);
    motionData[MotionQueryType::MotionRotationZ].store(rz, std::memory_order_relaxed);
}

float MelonInstance::getMotionData(MotionQueryType type)
{
    if (type < MotionQueryType::MotionAccelerationX || type > MotionQueryType::MotionRotationZ)
        return 0.0f;

    return motionData[type].load(std::memory_order_relaxed);
}

void MelonInstance::touchScreen(u16 x, u16 y)
{
    userTouch.store(PackedTouch::pack(x, y));
    // While a script runs, the emulator thread applies the touch before each frame instead
    if (!isLuaInputActive)
        nds->TouchScreen(x, y);
}

void MelonInstance::releaseScreen()
{
    userTouch.store(0);
    if (!isLuaInputActive)
        nds->ReleaseScreen();
}

void MelonInstance::pressKey(u32 key)
{
    // Special handling for Lid input
    if (key == 16 + 7)
    {
        nds->SetLidClosed(true);
    }
    else
    {
        u32 newMask = inputMask.fetch_and(~(1u << key)) & ~(1u << key);
        if (!isLuaInputActive)
            nds->SetKeyMask(newMask);
    }
}

void MelonInstance::releaseKey(u32 key)
{
    // Special handling for Lid input
    if (key == 16 + 7)
    {
        nds->SetLidClosed(false);
    }
    else
    {
        u32 newMask = inputMask.fetch_or(1u << key) | (1u << key);
        if (!isLuaInputActive)
            nds->SetKeyMask(newMask);
    }
}

int MelonInstance::readAudioOutput(s16* buffer, int length)
{
    return nds->SPU.ReadOutput(buffer, length);
}

void MelonInstance::setAudioOutputSkew(double skew)
{
    nds->SPU.SetOutputSkew(skew);
}

int MelonInstance::trimAudioOutput(int thresholdFrames, int keepFrames)
{
    return nds->SPU.TrimOutputIfAbove(thresholdFrames, keepFrames);
}

int MelonInstance::getAudioOutputBufferFill()
{
    return nds->SPU.GetOutputSize();
}

bool MelonInstance::takeScreenshot(int& width, int& height)
{
    return screenshotRenderer->takeScreenshot(width, height);
}

void MelonInstance::loadCheats(std::list<Cheat> cheats)
{
    std::vector<ARCode> codeList;

    for (auto cheat : cheats)
    {
        ARCode arCode {
            .Enabled = true,
            .Code = cheat.code,
        };
        codeList.push_back(arCode);
    }

    // The emulator thread walks the AR engine's list during a frame, so it swaps the new one in itself (applyPendingCheats())
    std::lock_guard lock(pendingCheatsMutex);
    pendingCheats = std::move(codeList);
    hasPendingCheats.store(true, std::memory_order_release);
}

void MelonInstance::applyPendingCheats()
{
    std::lock_guard lock(pendingCheatsMutex);
    nds->AREngine.Cheats = std::move(pendingCheats);
    pendingCheats.clear();
    hasPendingCheats.store(false, std::memory_order_relaxed);
}

int MelonInstance::sendNetPacket(u8* data, int length)
{
    return net->SendPacket(data, length, instanceId);
}

int MelonInstance::receiveNetPacket(u8* data)
{
    return net->RecvPacket(data, instanceId);
}

Frame* MelonInstance::getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs)
{
    return frameQueue.getPresentFrame(deadline, vsyncTimeNs, dueToleranceNs, upcomingFrameDueNs);
}

void MelonInstance::updateConfiguration(std::shared_ptr<EmulatorConfiguration> newConfiguration)
{
    if (nds)
    {
        nds->SPU.SetInterpolation(static_cast<AudioInterpolation>(newConfiguration->audioSettings.audioInterpolation));
        nds->SPU.SetDegrade10Bit(static_cast<AudioBitDepth>(newConfiguration->audioSettings.audioBitrate));
    }

    rewindManager.RequestSettings(newConfiguration->rewindEnabled != 0, newConfiguration->rewindLengthSeconds, newConfiguration->rewindCaptureSpacingSeconds);

    luaDrawingsInScreenshots.store(newConfiguration->luaDrawingsInScreenshots, std::memory_order_relaxed);
    storeConfiguration(currentConfiguration, newConfiguration);
    isRenderConfigurationDirty = true;
}

void MelonInstance::setupAchievements(
    std::list<RetroAchievements::RAAchievement> achievements,
    std::list<RetroAchievements::RALeaderboard> leaderboards,
    std::optional<std::string> richPresenceScript
)
{
    if (instanceId == 0)
    {
        retroAchievementsManager->LoadAchievements(achievements);
        retroAchievementsManager->LoadLeaderboards(leaderboards);
        if (richPresenceScript)
            retroAchievementsManager->SetupRichPresence(*richPresenceScript);
    }
}

void MelonInstance::unloadRetroAchievementsData()
{
    retroAchievementsManager->UnloadEverything();
}

std::string MelonInstance::getRichPresenceStatus()
{
    if (instanceId == 0 && retroAchievementsManager)
        return retroAchievementsManager->GetRichPresenceStatus();
    else
        return "";
}

std::vector<RetroAchievements::RARuntimeAchievement> MelonInstance::getRuntimeAchievements()
{
    if (instanceId == 0 && retroAchievementsManager)
        return retroAchievementsManager->GetRuntimeAchievements();
    else
        return { };
}

void MelonInstance::logDebugFrameState(bool isFastForward, float fps, int64_t lastFrameWorkNs)
{
    DebugLog::onFrame(*nds, isFastForward, fps, lastFrameWorkNs);
}

pid_t MelonInstance::getGpu2DThreadId()
{
    Platform::Thread* thread = nds->GPU.Get2DThread();
    return thread ? Platform::GetThreadTid(thread) : 0;
}

pid_t MelonInstance::getGlThreadId()
{
    return glThread ? Platform::GetThreadTid(glThread->GetThread()) : 0;
}

#ifdef MELONADE_DEBUG_TOOLS
void MelonInstance::takeCaptureStats(CaptureStats& stats)
{
    melonDS::Renderer3D& renderer = nds->GPU.GPU3D.GetCurrentRenderer();
    stats.maps = renderer.CaptureMapCount;
    stats.waitNs = renderer.CaptureMapWaitNs;
    stats.spinNs = renderer.CaptureSpinNs;
    stats.spanNs = renderer.CaptureSpanNs;
    renderer.CaptureMapCount = 0;
    renderer.CaptureMapWaitNs = 0;
    renderer.CaptureSpinNs = 0;
    renderer.CaptureSpanNs = 0;
}

#endif

void MelonInstance::setBatteryLevels()
{
    if (consoleType == 1)
    {
        auto dsi = static_cast<DSi*>(nds);
        dsi->I2C.GetBPTWL()->SetBatteryLevel(DSi_BPTWL::batteryLevel_Full);
        dsi->I2C.GetBPTWL()->SetBatteryCharging(false);
    }
    else
    {
        nds->SPI.GetPowerMan()->SetBatteryLevelOkay(true);
    }
}

void MelonInstance::setDateTime()
{
    std::time_t t = std::time(0);
    std::tm now = {};
    if (!localtime_r(&t, &now))
        return;

    nds->RTC.SetDateTime(now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec);
}

void MelonInstance::syncDateTimeToDevice()
{
    // Only move the RTC forward, since games like Pokemon treat a backward clock as tampering.
    if (!nds || !loadConfiguration(currentConfiguration)->syncRtcToDevice)
        return;

    int year, month, day, hour, minute, second;
    nds->RTC.GetDateTime(year, month, day, hour, minute, second);

    // Compare with timegm so DST plays no part, or the clock could go backward in the fall-back hour.
    std::tm dsTime = {};
    dsTime.tm_year = year - 1900;
    dsTime.tm_mon = month - 1;
    dsTime.tm_mday = day;
    dsTime.tm_hour = hour;
    dsTime.tm_min = minute;
    dsTime.tm_sec = second;
    std::time_t dsWallClock = timegm(&dsTime);

    std::time_t t = std::time(0);
    std::tm deviceTime = {};
    if (!localtime_r(&t, &deviceTime))
        return;
    std::time_t deviceWallClock = timegm(&deviceTime);

    if (dsWallClock == (std::time_t) -1 || deviceWallClock == (std::time_t) -1)
        return;

    // Ignore small differences so that a quick pause doesn't touch the clock
    const std::time_t MIN_DRIFT_SECONDS = 5;
    if (deviceWallClock - dsWallClock >= MIN_DRIFT_SECONDS)
        setDateTime();
}

}