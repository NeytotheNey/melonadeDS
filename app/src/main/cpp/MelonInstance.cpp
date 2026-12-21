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
#include "GPU3D_OpenGL.h"
// Shadow2D::MaxSharpAffineScale for the "Sharper rotated 2D" setting, and Shadow2DRecorder::AffineDebug for debug.melonade.gpu2daffine
#include "GPU_Shadow2D.h"
#include "FrontendContext.h"
#include "MelonInstance.h"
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

const int REWIND_BUFFER_SIZE = 1024 * 1024 * 20; // Use 20MB per savestate
const int REWIND_SCREENSHOT_WIDTH = 256;
const int REWIND_SCREENSHOT_HEIGHT = 384;
const int REWIND_SCREENSHOT_SIZE = REWIND_SCREENSHOT_WIDTH * REWIND_SCREENSHOT_HEIGHT * 4;
// GPU::OutputCap: the frames a new need from the frontend has to hold for before the renderer gets it (MelonInstance::runFrame)
const int OUTPUT_NEED_STABLE_FRAMES = 30;
// Frames a lower sun guard band must hold before the render view shrinks (3 s of game time).
const int SUN_GUARD_HOLD_FRAMES = 180;
// debug.melonade.dynres 2: the paced frames between flips of the scale (MelonInstance::runDynamicRes), 5 s.
const int DYNRES_FLIP_FRAMES = 300;
// Depth focus easing: how far it moves per scene and how many frames it holds once none is drawn.
const float DEPTH_FOCUS_EASE = 0.35f;
const int DEPTH_FOCUS_HOLD_FRAMES = 8;
#ifdef MELONADE_DEBUG_TOOLS
// debug.melonade.onescreen's frame, a GBA screen's size
const int ONE_SCREEN_TEST_WIDTH = 240;
const int ONE_SCREEN_TEST_HEIGHT = 160;
#endif
// View distance of a depth value (W-buffered or via the projection's depth rows); negative without a camera.
static double depthDistance(double value, bool wbuffer, const std::array<float, 16>& proj)
{
    if (wbuffer)
        return value / 4096.0;
    double ndc = (value - 0x7FFE00) / 8388608.0;
    double denominator = proj[10] - ndc * proj[11];
    if (std::abs(denominator) < 1e-9)
        return -1.0;
    double distance = (proj[14] - ndc * proj[15]) / denominator;
    return std::isfinite(distance) && distance > 0.0 ? distance : -1.0;
}

static double distanceDepth(double distance, bool wbuffer, const std::array<float, 16>& proj)
{
    if (wbuffer)
        return distance * 4096.0;
    double denominator = proj[15] - distance * proj[11];
    if (std::abs(denominator) < 1e-9)
        return -1.0;
    return (proj[14] - distance * proj[10]) / denominator * 8388608.0 + 0x7FFE00;
}

// Free atomic functions because the NDK's libc++ has no std::atomic<std::shared_ptr> and libstdc++ deprecates them in C++20.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
static std::shared_ptr<EmulatorConfiguration> loadConfiguration(const std::shared_ptr<EmulatorConfiguration>& configuration)
{
    return std::atomic_load(&configuration);
}

static void storeConfiguration(std::shared_ptr<EmulatorConfiguration>& configuration, const std::shared_ptr<EmulatorConfiguration>& newConfiguration)
{
    std::atomic_store(&configuration, newConfiguration);
}
#pragma GCC diagnostic pop

// The player's touch in one word (MelonInstance::userTouch): a down flag, x and y
struct PackedTouch
{
    static constexpr u32 DOWN = 1u << 31;

    bool isDown;
    u16 x;
    u16 y;

    static u32 pack(u16 x, u16 y) { return DOWN | ((u32) (x & 0x7FFF) << 16) | y; }
    static PackedTouch unpack(u32 word) { return { (word & DOWN) != 0, (u16) ((word >> 16) & 0x7FFF), (u16) (word & 0xFFFF) }; }
};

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
    currentConfiguration(configuration),
    screenshotRenderer(std::move(screenshotRenderer)),
    rewindManager(configuration->rewindEnabled, configuration->rewindLengthSeconds, configuration->rewindCaptureSpacingSeconds, REWIND_BUFFER_SIZE, REWIND_SCREENSHOT_SIZE)
{
#ifdef MELONADE_DEBUG_TOOLS
    // Before the console is built, so its lines already follow logaserror
    DebugProperties::readLogAsError();
#endif

    // Software renderer is always used during initialisation. Actual renderer will be set of first frame run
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
        firmwareSave = std::make_unique<SaveManager>(firmwarePath.string());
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
    FileHandle* sramFile = Platform::OpenFile(sramPath, FileMode::Read);
    if (!sramFile)
    {
        return false;
    }
    else if (!Platform::CheckFileWritable(sramPath))
    {
        return false;
    }

    sramFileLength = (u32) Platform::FileLength(sramFile);

    FileRewind(sramFile);
    sramData = std::make_unique<u8[]>(sramFileLength);
    FileRead(sramData.get(), sramFileLength, 1, sramFile);
    CloseFile(sramFile);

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

    FileHandle* saveFile = Platform::OpenFile(sramPath, FileMode::Read);
    if (!saveFile)
    {
        return false;
    }
    else if (!Platform::CheckFileWritable(sramPath))
    {
        return false;
    }

    sramFileLength = (u32) FileLength(saveFile);

    if (sramFileLength > 0)
    {
        FileRewind(saveFile);
        sramData = std::make_unique<u8[]>(sramFileLength);
        FileRead(sramData.get(), sramFileLength, 1, saveFile);
    }
    CloseFile(saveFile);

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

void MelonInstance::updateSunGuard()
{
    // Compute and Software have no guard band, and their render view drops it at once
    if (currentRenderer != Renderer::OpenGl)
    {
        sunGuard = {};
        pendingSunGuard = {};
        pendingSunGuardFrames = {};
        return;
    }
    // The newest script's sun request, else the frontend's, only while on; the script value lags one frame.
    std::optional<int> scriptGuard = luaEngine.sunGuard();
    int guard = scriptGuard ? *scriptGuard : (frontendSun.On ? frontendSunGuard : 0);
    // Shrunk above 4x by the renderer scale, so the band follows a settings change a frame later via the hold.
    guard = sunGuardForScale(guard, static_cast<GLRenderer&>(nds->GPU.GetRenderer3D()).GetScaleFactor());
    // The sides that sun's march can leave the shown screen through, all four until a scene had a camera
    SunGuardSides sides;
    if (guard > 0 && hasSunCamera && !isSunGuardOnAllSides)
    {
        SunShadows sun = luaEngine.sunShadows();
        int shownWidth = WideMelon::SanitizeWidth(wideViewWidth);
        int shownMargin = WideMelon::SanitizeMargin(wideViewMargin, shownWidth);
        sides = pickSunGuardSides(sun.On ? sun.Direction : frontendSun.Direction, sunCameraProjection, sunCameraViewport, shownWidth, shownMargin);
    }
    const FrameGuard wanted { sides.left ? guard : 0, sides.right ? guard : 0, sides.top ? guard : 0, sides.bottom ? guard : 0 };

    // Each side on its own
    static constexpr int FrameGuard::* SIDES[] = { &FrameGuard::left, &FrameGuard::right, &FrameGuard::top, &FrameGuard::bottom };
    for (int i = 0; i < 4; i++)
    {
        int FrameGuard::* side = SIDES[i];
        if (wanted.*side >= sunGuard.*side)
        {
            sunGuard.*side = wanted.*side;
            pendingSunGuard.*side = wanted.*side;
            pendingSunGuardFrames[i] = 0;
            continue;
        }
        if (wanted.*side != pendingSunGuard.*side)
        {
            pendingSunGuard.*side = wanted.*side;
            pendingSunGuardFrames[i] = 0;
        }
        if (++pendingSunGuardFrames[i] >= SUN_GUARD_HOLD_FRAMES)
            sunGuard.*side = wanted.*side;
    }
}

void MelonInstance::updateRenderView()
{
    int shownWidth = WideMelon::SanitizeWidth(wideViewWidth);
    int shownMargin = WideMelon::SanitizeMargin(wideViewMargin, shownWidth);
    SunGuardView next = sunGuardView(shownWidth, shownMargin, sunGuard);
    SunGuardView view = next;
    if (currentRenderer == Renderer::OpenGl && (next.guard != FrameGuard {} || renderViewGuard != FrameGuard {}))
    {
        const GPU3D& gpu3d = nds->GPU.GPU3D;
        SunGuardView drawn { gpu3d.RenderViewWidth, gpu3d.RenderViewMargin, gpu3d.RenderViewShiftX - debugViewShiftX,
                             gpu3d.RenderViewShiftY - debugViewShiftY, {} };
        SunGuardView building { gpu3d.GetViewWidth(), gpu3d.GetViewMargin(), gpu3d.GetViewShiftX() - debugViewShiftX,
                                gpu3d.GetViewShiftY() - debugViewShiftY, {} };
        view = sunGuardStep(drawn, building, next);
    }
    int width = wideViewWidth;
    int margin = wideViewMargin;
    if (view.guard != FrameGuard {})
    {
        width = view.width;
        margin = view.margin;
    }
    // Debug: a line for each change of the band
    if (view.guard != renderViewGuard)
    {
        LOG_INFO(LOG_TAG_DEBUG, "SUNGUARD %d %d %d %d: view %d margin %d shift %d,%d (shown %d margin %d)", view.guard.left, view.guard.right,
                 view.guard.top, view.guard.bottom, width, margin, view.shiftX, view.shiftY, shownWidth, shownMargin);
    }
    bool isViewChanged = width != renderViewWidth || margin != renderViewMargin;
    renderViewWidth = width;
    renderViewMargin = margin;
    renderViewShiftX = view.shiftX;
    renderViewShiftY = view.shiftY;
    renderViewGuard = view.guard;
    // Only an existing GL or Compute renderer needs telling, since updateRenderer() applies the view to a new one.
    if (isRenderConfigurationDirty)
        return;
    if (currentRenderer == Renderer::OpenGl)
    {
        auto& glRenderer = static_cast<GLRenderer&>(nds->GPU.GetRenderer3D());
        if (isViewChanged)
        {
            glRenderer.SetViewWidth(renderViewWidth);
            glRenderer.SetViewMargin(renderViewMargin);
        }
        // Every frame, as it only clamps
        glRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
        // Also when only the guard changed, as the same render then crops differently
        noteRenderView(renderViewGuard);
    }
    else if (currentRenderer == Renderer::Compute && isViewChanged)
    {
        auto& computeRenderer = static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D());
        computeRenderer.SetViewWidth(renderViewWidth);
        computeRenderer.SetViewMargin(renderViewMargin);
    }
}

void MelonInstance::noteRenderView(const FrameGuard& guard)
{
    auto& glRenderer = static_cast<GLRenderer&>(nds->GPU.GetRenderer3D());
    RenderViewNote note { glRenderer.GetViewWidth(), glRenderer.GetViewMargin(), glRenderer.GetViewShiftX(), glRenderer.GetViewShiftY(), guard };
    int size = (int) renderViewNotes.size();
    if (renderViewNoteCount > 0)
    {
        const RenderViewNote& newest = renderViewNotes[(renderViewNoteNext + size - 1) % size];
        if (newest.width == note.width && newest.margin == note.margin && newest.shiftX == note.shiftX && newest.shiftY == note.shiftY
            && newest.guard == note.guard)
            return;
    }
    renderViewNotes[renderViewNoteNext] = note;
    renderViewNoteNext = (renderViewNoteNext + 1) % size;
    renderViewNoteCount = std::min(renderViewNoteCount + 1, size);
}

FrameGuard MelonInstance::getFrameGuard(int width, int margin, int shiftX, int shiftY) const
{
    // A view no note has (the renderer fell back to another) gets the least guard its shift needs
    const FrameGuard* noted = nullptr;
    int size = (int) renderViewNotes.size();
    for (int i = 1; i <= renderViewNoteCount; i++)
    {
        const RenderViewNote& note = renderViewNotes[(renderViewNoteNext + size - i) % size];
        if (note.width == width && note.margin == margin && note.shiftX == shiftX && note.shiftY == shiftY)
        {
            noted = &note.guard;
            break;
        }
    }
    return frameGuardFor(width, margin, shiftX, shiftY, noted);
}

u32 MelonInstance::runFrame(int64_t presentDueTimeNs)
{
#ifdef MELONADE_DEBUG_TOOLS
    if (isOneScreenTestPatternOn) [[unlikely]]
        return runOneScreenTestPatternFrame(presentDueTimeNs);
#endif

    u32 requestedView = requestedWideView.load(std::memory_order_relaxed);
    wideViewWidth = (int) (requestedView & 0xFFFF);
    wideViewMargin = (int) (requestedView >> 16);
    updateSunGuard();
    updateRenderView();

    // Cleared first, so a configuration that arrives during updateRenderer() is applied on the next frame
    if (isRenderConfigurationDirty.exchange(false))
    {
        auto start = std::chrono::steady_clock::now();
        updateRenderer();
        // A scale change from dynamic resolution, timed for the DYNRES line
        if (isDynResSwitchPending) [[unlikely]]
        {
            isDynResSwitchPending = false;
            int64_t switchNs = std::chrono::nanoseconds(std::chrono::steady_clock::now() - start).count();
            dynResMaxSwitchNs = std::max(dynResMaxSwitchNs, switchNs);
        }
    }
    // Runs after updateRenderer() and before SetOutputNeed, because the output cap follows the shadow.
    applyShadow2DMode();

    if (hasPendingRewindSettings.load(std::memory_order_acquire)) [[unlikely]]
        applyRewindSettings();
    if (hasPendingCheats.load(std::memory_order_acquire)) [[unlikely]]
        applyPendingCheats();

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

    int screenWidth;
    // The whole frame's height: the top half (192 + 2 * margin rows), the 2 row gap and the bottom screen's 192, at the frame's scale.
    int frameHeight;
    // In DS pixels, with the 256 wide bottom screen centered under it between black bars when this is wider
    int topScreenWidth = 256;
    // The WideMelon camera's rows above and below the top screen's 192, in DS pixels (always 0 on Software)
    int topScreenMargin = 0;
    // The sun's guard band in both of those (OpenGL only)
    FrameGuard topScreenGuard {};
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
        topScreenGuard = getFrameGuard(topScreenWidth, topScreenMargin, glRenderer.GetOutputShiftX(), glRenderer.GetOutputShiftY());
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
        screenWidth = topScreenWidth * scale;
        frameHeight = (192 + 2 * topScreenMargin + 2 + 192) * scale;
    }
    else
    {
        screenWidth = 256;
        frameHeight = 192 + 2 + 192;
    }

    Frame* renderFrame = frameQueue.getRenderFrame();

    GpuFenceDisplay currentDisplay = getCurrentGpuFenceDisplay();
    // Delete old render fence
    if (renderFrame->renderFence)
    {
        destroyGpuFence(currentDisplay, renderFrame->renderFence);
        renderFrame->renderFence = 0;
    }

    // Ensure presentation is finished
    if (renderFrame->presentFence)
    {
        waitGpuFence(currentDisplay, renderFrame->presentFence);
    }

    // Validate frame after ensuring that the frame has finished presenting
    frameQueue.validateRenderFrame(renderFrame, screenWidth, frameHeight);
    renderFrame->topScreenWidth = topScreenWidth;
    renderFrame->topScreenMargin = topScreenMargin;
    renderFrame->topScreenGuard = topScreenGuard;
    renderFrame->oneScreenHeight = 0;
    // Depth effects need the top half's depth, which only OpenGL provides; script requests lag one frame.
    bool isDepthWanted = currentRenderer == Renderer::OpenGl && (isFrontendDepthWanted.load(std::memory_order_relaxed) || luaEngine.wantsDepth());
    // The top half's rows of the frame's (192 + 2 * margin + 2 + 192) * scale
    int depthRows = isDepthWanted ? frameHeight / (386 + 2 * topScreenMargin) * (192 + 2 * topScreenMargin) : 0;
    frameQueue.validateDepthTexture(renderFrame, depthRows);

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

    bool hasLuaFrameRun = false;
    if (luaEngine.isActive() || isLuaInputActive) [[unlikely]]
        hasLuaFrameRun = runLuaFrame();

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
    if (restoreCompShownHalves)
        nds->GPU.CompShownHalves = savedCompShownHalves;
    retroAchievementsManager->FrameUpdate();
    // Returns at once for a game the field read doesn't know, or one nothing asked about
    gameState.update(nds);

    if (!isRendererAccelerated)
    {
        int frontbuf = nds->GPU.FrontBuffer;
        if (nds->GPU.Framebuffer[frontbuf][0] && nds->GPU.Framebuffer[frontbuf][1])
        {
            glBindTexture(GL_TEXTURE_2D, renderFrame->frameTexture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, nds->GPU.Framebuffer[frontbuf][0].get());
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 192 + 2, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, nds->GPU.Framebuffer[frontbuf][1].get());
            glBindTexture(GL_TEXTURE_2D, 0);
            renderFrame->halvesAt1x = 0;
            renderFrame->drawnHalves = 3;
            renderFrame->topWingLines = 0;
            renderFrame->hasDepth = false;
            renderFrame->depthCameraValid = false;
            renderFrame->depthFocus = NO_DEPTH_FOCUS;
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
            renderFrame->scaleAt1x = outputLayout.Scale;
            renderFrame->halfScaleAt1x = outputLayout.HalfScale;
            renderFrame->topWingLines = outputLayout.TopWingLines;
            renderFrame->hasDepth = outputLayout.HasDepth && renderFrame->depthTexture != 0;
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

    // on_frame_end() also draws Lua drawings; a stopping script's drawings are left out so the overlay empties.
    if (hasLuaFrameRun) [[unlikely]]
        luaEngine.endFrame();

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

    bool isSleeping = nds->CPUStop & CPUStop_Sleep;
    sleeping.store(isSleeping, std::memory_order_relaxed);
    if (!isSleeping) [[likely]]
    {
        renderFrame->renderFence = createGpuFence(currentDisplay);
        glFlush();
        frameQueue.pushRenderedFrame(renderFrame, presentDueTimeNs);
    }
    else
    {
        frameQueue.discardRenderedFrame(renderFrame);
    }

    if (ndsSave)
        ndsSave->CheckFlush();

    if (gbaSave)
        gbaSave->CheckFlush();

    if (firmwareSave)
        firmwareSave->CheckFlush();

    frame++;
    // The last capture's screenshot, once the GPU has it
    if (screenshotRenderer->isScreenshotReadbackPending()) [[unlikely]]
        finishRewindScreenshot(false);
    rewindManager.PrepareNextRewindSaveState();

    bool needsRewindCapture = rewindManager.ShouldCaptureState(frame);
    bool needsScreenshot = screenshotRenderer->isScreenshotPending();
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
        if (needsScreenshot)
            screenshotRenderer->renderScreenshot(&nds->GPU, currentRenderer, renderFrame, screenshotOverlay);
        else
            screenshotRenderer->startScreenshotReadback(&nds->GPU, currentRenderer, renderFrame, screenshotOverlay);
    }

    if (needsRewindCapture)
    {
        auto nextRewindState = rewindManager.GetNextRewindSaveState(frame);
        saveRewindState(nextRewindState);
#ifdef MELONADE_DEBUG_TOOLS
        // Mostly the core's savestate copy (~20 MB in DSi mode)
        double captureMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - captureStart).count();
        LOG_INFO_QUEUED(LOG_TAG_DEBUG, "REWIND frame=%d capture_ms=%.3f size=%u", frame, captureMs, nextRewindState->bufferContentSize);
#endif
    }

    return nLines;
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
    Frame* renderFrame = frameQueue.getRenderFrame();
    GpuFenceDisplay currentDisplay = getCurrentGpuFenceDisplay();
    if (renderFrame->renderFence)
    {
        destroyGpuFence(currentDisplay, renderFrame->renderFence);
        renderFrame->renderFence = 0;
    }
    if (renderFrame->presentFence)
        waitGpuFence(currentDisplay, renderFrame->presentFence);

    frameQueue.validateRenderFrame(renderFrame, ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT);
    frameQueue.validateDepthTexture(renderFrame, 0);
    renderFrame->topScreenWidth = ONE_SCREEN_TEST_WIDTH;
    renderFrame->topScreenMargin = 0;
    renderFrame->topScreenGuard = {};
    renderFrame->oneScreenHeight = ONE_SCREEN_TEST_HEIGHT;
    renderFrame->overlayRows[0] = {};
    renderFrame->overlayRows[1] = {};
    renderFrame->halvesAt1x = 0;
    renderFrame->drawnHalves = 3;
    renderFrame->topWingLines = 0;
    renderFrame->hasDepth = false;
    renderFrame->depthCameraValid = false;
    renderFrame->depthFocus = NO_DEPTH_FOCUS;

    fillOneScreenTestPattern(oneScreenTestPattern.data(), ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT, frame);
    glBindTexture(GL_TEXTURE_2D, renderFrame->frameTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ONE_SCREEN_TEST_WIDTH, ONE_SCREEN_TEST_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, oneScreenTestPattern.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    renderFrame->renderFence = createGpuFence(currentDisplay);
    glFlush();
    frameQueue.pushRenderedFrame(renderFrame, presentDueTimeNs);
    frame++;

    // A save state's screenshot; rewind captures don't run, as the DS doesn't
    if (screenshotRenderer->isScreenshotPending())
        screenshotRenderer->renderScreenshot(&nds->GPU, currentRenderer, renderFrame, nullptr);
    return LINES_PER_FRAME;
}
#endif

float MelonInstance::updateDepthFocus(const melonDS::DepthCamera& camera)
{
    const melonDS::DepthFocus& focus = camera.Focus;
    double target = focus.Found ? depthDistance(focus.Depth, focus.WBuffer, camera.Proj) : -1.0;
    if (target <= 0.0)
    {
        // Held for a door's first frames, which don't draw the player yet; longer, the camera may have moved without her
        focusMissingFrames = std::min(focusMissingFrames + 1, DEPTH_FOCUS_HOLD_FRAMES + 1);
        if (focusMissingFrames > DEPTH_FOCUS_HOLD_FRAMES)
            focusDistance = -1.0f;
    }
    else
    {
        // Ease the view distance per scene; take a new one as is after the hold ran out or a W-buffer change.
        if (focus.Scene != focusScene)
        {
            bool snap = focusDistance < 0.0f || focus.WBuffer != isFocusWBuffer;
            focusDistance = snap ? (float) target : focusDistance + ((float) target - focusDistance) * DEPTH_FOCUS_EASE;
            isFocusWBuffer = focus.WBuffer;
            focusScene = focus.Scene;
        }
        focusMissingFrames = 0;
    }
    if (focusDistance < 0.0f)
        return NO_DEPTH_FOCUS;

    // As this frame's depth holds it, which a held focus from a scene with another buffer still maps onto
    double value = distanceDepth(focusDistance, focus.WBuffer, camera.Proj);
    if (!std::isfinite(value) || value <= 0.0)
        return NO_DEPTH_FOCUS;
    return (float) (std::clamp(value, 1.0, 16777214.0) / 16777215.0);
}

void MelonInstance::applyRewindSettings()
{
    std::optional<RewindSettings> settings;
    {
        std::lock_guard lock(rewindSettingsMutex);
        settings = pendingRewindSettings;
        pendingRewindSettings.reset();
        hasPendingRewindSettings.store(false, std::memory_order_relaxed);
    }

    if (!settings)
        return;

    // Turning rewind off or shortening the window frees states, so the last capture's screenshot is put in its state first
    finishRewindScreenshot(true);
    rewindManager.UpdateRewindSettings(settings->enabled, settings->lengthSeconds, settings->captureSpacingSeconds);
}

void MelonInstance::finishRewindScreenshot(bool wait)
{
    // If the save failed no state waits for it and the screenshot is dropped; resets and rewinds cannot interleave.
    RewindSaveState* state = rewindManager.FindRewindSaveState(pendingRewindScreenshotFrame);
    if (screenshotRenderer->finishScreenshotReadback(state ? state->screenshot : nullptr, wait))
        pendingRewindScreenshotFrame = -1;
}

void MelonInstance::stop()
{
    luaEngine.stop();

    // Keep the manager until the instance is destroyed, because other threads use it under presentationMutex.
    screenshotRenderer->cleanup();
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

    {
        std::lock_guard lock(rewindSettingsMutex);
        pendingRewindSettings = RewindSettings { newConfiguration->rewindEnabled != 0, newConfiguration->rewindLengthSeconds, newConfiguration->rewindCaptureSpacingSeconds };
        hasPendingRewindSettings.store(true, std::memory_order_release);
    }

    luaDrawingsInScreenshots.store(newConfiguration->luaDrawingsInScreenshots, std::memory_order_relaxed);
    storeConfiguration(currentConfiguration, newConfiguration);
    isRenderConfigurationDirty = true;
}

void MelonInstance::requestNdsSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (ndsSave)
        ndsSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

void MelonInstance::requestGbaSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (gbaSave)
        gbaSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

void MelonInstance::syncNdsSaveFromState(const u8* saveData, u32 saveLength)
{
    if (ndsSave)
        ndsSave->SyncFromState(saveData, saveLength);
}

void MelonInstance::syncGbaSaveFromState(const u8* saveData, u32 saveLength)
{
    if (gbaSave)
        gbaSave->SyncFromState(saveData, saveLength);
}

void MelonInstance::requestFirmwareSaveWrite(const u8* saveData, u32 saveLength, u32 writeOffset, u32 writeLength)
{
    if (firmwareSave)
        firmwareSave->RequestFlush(saveData, saveLength, writeOffset, writeLength);
}

bool MelonInstance::saveState(Savestate* state)
{
    if (!retroAchievementsManager->DoSavestate(state))
        return false;

    return nds->DoSavestate(state);
}

bool MelonInstance::loadState(Savestate* state)
{
    if (!loadStateWithBackup(state))
        return false;

    // Loads happen on other threads, so the scripts hear about it before the next frame
    luaEngine.notifyStateLoaded();
    return true;
}

size_t MelonInstance::serializeState(u8* buffer, size_t size)
{
    // The same bytes as a growing buffer gives, as long as the state fits
    Savestate state(buffer, (u32) std::min<size_t>(size, UINT32_MAX), true);
    if (state.Error || !saveState(&state) || state.Error)
        return 0;

    return state.Length();
}

bool MelonInstance::deserializeState(const u8* data, size_t size)
{
    if (size > UINT32_MAX)
        return false;

    // Reading never writes, so the const_cast is safe
    Savestate state(const_cast<u8*>(data), (u32) size, false);
    return loadState(&state);
}

bool MelonInstance::restoreState(Savestate* state)
{
    if (!retroAchievementsManager->DoSavestate(state))
        return false;

    if (!nds->DoSavestate(state))
        return false;

    gameState.reset();
    setBatteryLevels();
    setDateTime();
    return true;
}

bool MelonInstance::loadStateWithBackup(Savestate* state)
{
    // A bad header (wrong magic, version or length, as in a truncated file) is found when the state is opened, before anything is loaded
    if (state->Error)
        return false;

    std::unique_ptr<Savestate> backup = std::make_unique<Savestate>(Savestate::DEFAULT_SIZE);
    if (backup->Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to allocate memory for state backup\n");
        return false;
    }

    if (!saveState(backup.get()) || backup->Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to back up state, aborting load\n");
        return false;
    }

    // The core doesn't stop at the first error, so a load that fails partway leaves the emulator half-loaded
    if (!restoreState(state) || state->Error)
    {
        // The backup was saved (and finished), so it's read back through a state that loads from its buffer
        Savestate backupState(backup->Buffer(), backup->Length(), false);
        if (backupState.Error || !restoreState(&backupState) || backupState.Error)
            Platform::Log(Platform::LogLevel::Error, "Failed to load backup state\n");
        else
            Platform::Log(Platform::LogLevel::Info, "Backup state loaded\n");

        return false;
    }

    return true;
}

void MelonInstance::getLuaGameInfo(std::string& code, std::string& title)
{
    code.clear();
    title.clear();
    if (auto cart = nds->NDSCartSlot.GetCart())
    {
        code.assign(cart->GetHeader().GameCode, strnlen(cart->GetHeader().GameCode, 4));
        title.assign(cart->GetHeader().GameTitle, strnlen(cart->GetHeader().GameTitle, 12));
    }
}

const char* MelonInstance::getLuaScene()
{
    return GameState::getSceneName(gameState.getSceneForScript(nds));
}

template <typename T>
static bool readLuaTcm(ARMv5& arm9, u32 address, T& value)
{
    if (address < arm9.ITCMSize)
    {
        memcpy(&value, &arm9.ITCM[address & (ITCMPhysicalSize - 1)], sizeof(T));
        return true;
    }
    if ((address & arm9.DTCMMask) == arm9.DTCMBase)
    {
        memcpy(&value, &arm9.DTCM[address & (DTCMPhysicalSize - 1)], sizeof(T));
        return true;
    }
    return false;
}

template <typename T>
static bool writeLuaTcm(NDS& nds, u32 address, T value)
{
    ARMv5& arm9 = nds.ARM9;
    if (address < arm9.ITCMSize)
    {
        memcpy(&arm9.ITCM[address & (ITCMPhysicalSize - 1)], &value, sizeof(T));
        // Code can run from ITCM, so drop any JIT block compiled from it (like ARMv5::DataWrite does)
        nds.JIT.CheckAndInvalidate<0, ARMJIT_Memory::memregion_ITCM>(address);
        return true;
    }
    if ((address & arm9.DTCMMask) == arm9.DTCMBase)
    {
        memcpy(&arm9.DTCM[address & (DTCMPhysicalSize - 1)], &value, sizeof(T));
        return true;
    }
    return false;
}

template <typename T>
static T busReadLua(NDS& nds, u32 address, bool isArm9)
{
    if constexpr (sizeof(T) == 1)
        return isArm9 ? nds.ARM9Read8(address) : nds.ARM7Read8(address);
    else if constexpr (sizeof(T) == 2)
        return isArm9 ? nds.ARM9Read16(address) : nds.ARM7Read16(address);
    else
        return isArm9 ? nds.ARM9Read32(address) : nds.ARM7Read32(address);
}

template <typename T>
static void busWriteLua(NDS& nds, u32 address, T value, bool isArm9)
{
    // Through the bus like AR cheats, so that main RAM and shared WRAM writes invalidate the JIT there
    if constexpr (sizeof(T) == 1)
        isArm9 ? nds.ARM9Write8(address, value) : nds.ARM7Write8(address, value);
    else if constexpr (sizeof(T) == 2)
        isArm9 ? nds.ARM9Write16(address, value) : nds.ARM7Write16(address, value);
    else
        isArm9 ? nds.ARM9Write32(address, value) : nds.ARM7Write32(address, value);
}

template <typename T>
static const char* readLuaMemorySized(NDS& nds, u32 address, bool isArm7, u32& value)
{
    T sizedValue;
    if (isArm7 || !readLuaTcm(nds.ARM9, address, sizedValue))
    {
        // Reading some I/O registers has side effects (like popping the IPC FIFO), so they are off limits
        if ((address & 0xFF000000) == 0x04000000)
            return "can't read I/O register %s: reads can change the emulated state";

        sizedValue = busReadLua<T>(nds, address, !isArm7);
    }
    value = sizedValue;
    return nullptr;
}

template <typename T>
static const char* writeLuaMemorySized(NDS& nds, u32 address, bool isArm7, T value)
{
    if (isArm7 || !writeLuaTcm(nds, address, value))
        busWriteLua<T>(nds, address, value, !isArm7);
    return nullptr;
}

const char* MelonInstance::readLuaMemory(u32 address, int size, bool isArm7, u32& value)
{
    switch (size)
    {
        case 1:
            return readLuaMemorySized<u8>(*nds, address, isArm7, value);
        case 2:
            return readLuaMemorySized<u16>(*nds, address, isArm7, value);
        default:
            return readLuaMemorySized<u32>(*nds, address, isArm7, value);
    }
}

const char* MelonInstance::writeLuaMemory(u32 address, int size, bool isArm7, u32 value)
{
    switch (size)
    {
        case 1:
            return writeLuaMemorySized<u8>(*nds, address, isArm7, (u8) value);
        case 2:
            return writeLuaMemorySized<u16>(*nds, address, isArm7, (u16) value);
        default:
            return writeLuaMemorySized<u32>(*nds, address, isArm7, value);
    }
}

bool MelonInstance::saveLuaState(std::vector<u8>& data)
{
    // Like a player's save, with a buffer that grows as needed, keeping only the part the state uses
    Savestate state;
    if (state.Error)
        return false;

    if (!saveState(&state) || state.Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to create a savestate for a Lua script\n");
        return false;
    }

    const u8* buffer = static_cast<const u8*>(state.Buffer());
    data.assign(buffer, buffer + state.Length());
    return true;
}

bool MelonInstance::loadLuaState(const std::vector<u8>& data)
{
    // Like a player load: backed up, restored on failure, run between frames; the const_cast is safe as reading never writes.
    Savestate state(const_cast<u8*>(data.data()), (u32) data.size(), false);
    if (!loadStateWithBackup(&state))
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to load a Lua script's state\n");
        return false;
    }

    // The scripts are told by LuaEngine, which asked for the load
    return true;
}

RewindWindow MelonInstance::getRewindWindow()
{
    return RewindWindow {
        .currentFrame = frame,
        .rewindStates = rewindManager.GetRewindWindow(),
        .screenshotWidth = REWIND_SCREENSHOT_WIDTH,
        .screenshotHeight = REWIND_SCREENSHOT_HEIGHT,
    };
}

bool MelonInstance::loadRewindState(RewindSaveState rewindSaveState)
{
    Savestate* savestate = new Savestate(rewindSaveState.buffer, rewindSaveState.bufferContentSize, false);
    if (savestate->Error)
    {
        delete savestate;
        return false;
    }

    bool result = loadState(savestate);
    if (result)
    {
        frame = rewindSaveState.frame;
        rewindManager.OnRewindFromState(rewindSaveState);
    }

    delete savestate;

    return result;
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

void MelonInstance::updateRenderer()
{
    // One configuration for all of this, as the renderer it asks for decides the type of its render settings
    std::shared_ptr<EmulatorConfiguration> configuration = loadConfiguration(currentConfiguration);
    Renderer newRenderer = configuration->renderer;

    // A renderer that failed is only tried again once something else was asked for in between
    if (failedRenderer && *failedRenderer != newRenderer)
        failedRenderer.reset();

    // SporkGL is a compute renderer mode, so set it before the new renderer's Reset to get its programs on the first batch.
    int sporkGL = newRenderer == Renderer::Compute && static_cast<ComputeRenderSettings&>(*configuration->renderSettings).sporkGL ? 1 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    if (debugOverrides.sporkGL >= 0)
        sporkGL = debugOverrides.sporkGL;
#endif
    nds->GPU.SporkGL = sporkGL;
    // Every renderer gets it through the polygons' depth from the next scene; set before Reset so Compute's first batch has it.
    nds->GPU.PreciseDepth = configuration->preciseDepth;

    bool isNewRenderer = newRenderer != currentRenderer && !failedRenderer;
    if (isNewRenderer)
    {
        std::unique_ptr<Renderer3D> renderer;
        switch (newRenderer)
        {
            case Renderer::Software:
                renderer = std::make_unique<SoftRenderer>();
                break;
            case Renderer::OpenGl:
                renderer = GLRenderer::New();
                break;
            case Renderer::Compute:
                renderer = ComputeRenderer::New();
                break;
            default: __builtin_unreachable();
        }
        // New() returns nullptr on GL failure and the core falls back to software, so track it and do not retry.
        if (!renderer && newRenderer != Renderer::Software)
        {
            Platform::Log(Platform::LogLevel::Error, "Failed to create the %s renderer, using the software renderer\n", newRenderer == Renderer::OpenGl ? "OpenGL" : "Compute");
            currentRenderer = Renderer::Software;
            failedRenderer = newRenderer;
        }
        else
        {
            currentRenderer = newRenderer;
        }
        nds->GPU.SetRenderer3D(std::move(renderer));
        // An old renderer's views mean nothing to the new one's output
        renderViewNoteCount = 0;
    }

    int adaptive3D = configuration->adaptive3D;
    int dynamicRes = configuration->dynamicRes ? 1 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    // debug.melonade.adaptive3d and debug.melonade.dynres, 0 included, so the A/B scripts get the mode they set whatever the setting is
    if (debugOverrides.adaptive3d >= 0)
        adaptive3D = debugOverrides.adaptive3d;
    if (debugOverrides.dynres >= 0)
        dynamicRes = debugOverrides.dynres;
#endif
    // Before the renderer gets its scale below. The settings are only OpenGL ones while OpenGL is the renderer in use
    int userGlScale = currentRenderer == Renderer::OpenGl ? static_cast<OpenGlRenderSettings&>(*configuration->renderSettings).scale : 1;
    applyDynamicResMode(dynamicRes, adaptive3D, userGlScale, isNewRenderer);

    // The internal resolution the OpenGL and compute renderers are asked for, for the GPU 2D shadow below
    int renderScale = 1;
    switch (currentRenderer)
    {
        case Renderer::Software:
        {
            // The settings are only software ones if that's the renderer that was asked for, not the fallback
            if (newRenderer == Renderer::Software)
            {
                auto softwareRenderSettings = static_cast<SoftwareRenderSettings&>(*configuration->renderSettings);
                static_cast<SoftRenderer&>(nds->GPU.GetRenderer3D()).SetThreaded(softwareRenderSettings.threadedRendering, nds->GPU);
            }
            break;
        }
        case Renderer::OpenGl:
        {
            auto glRenderSettings = static_cast<OpenGlRenderSettings&>(*configuration->renderSettings);
            auto& glRenderer = static_cast<GLRenderer&>(nds->GPU.GetRenderer3D());
            // Every time, since the renderer may be a new one at 256, and first so a new renderer's targets are only sized once
            glRenderer.SetViewWidth(renderViewWidth);
            glRenderer.SetViewMargin(renderViewMargin);
            glRenderer.SetViewShift(renderViewShiftX + debugViewShiftX, renderViewShiftY + debugViewShiftY);
            // Dynamic resolution's scale while it's on, so all that follows the scale here and later follows it too
            int scale = dynResMode != 0 ? dynResScale : glRenderSettings.scale;
            glRenderer.SetRenderSettings(glRenderSettings.betterPolygons, scale);
            // The scale can resolve the view differently
            noteRenderView(renderViewGuard);
            renderScale = scale;
            break;
        }
        case Renderer::Compute:
        {
            auto computeRenderSettings = static_cast<ComputeRenderSettings&>(*configuration->renderSettings);
            auto& computeRenderer = static_cast<ComputeRenderer&>(nds->GPU.GetRenderer3D());
            // Same order as OpenGL so a new renderer's shaders compile once; Compute has no guard band.
            computeRenderer.SetViewWidth(wideViewWidth);
            computeRenderer.SetViewMargin(wideViewMargin);
            computeRenderer.SetRenderSettings(nds->GPU, computeRenderSettings.scale, computeRenderSettings.highResCoordinates);
            computeRenderer.SetColorDither(computeRenderSettings.colorDithering);
            renderScale = computeRenderSettings.scale;
            break;
        }
        default: __builtin_unreachable();
    }

    bool threaded2d = configuration->threaded2dRendering;
    bool hiresCapture = configuration->hiresCapture;
    int filter2d = configuration->filter2d ? 1 : 0;
    int edgeMark = configuration->edgeMarking ? 1 : 0;
    // The full fix (both of its bits), and only for the renderer that draws it: OpenGL, not the software fallback after a failed New()
    int glSeams = configuration->glSeams && currentRenderer == Renderer::OpenGl ? 3 : 0;
#ifdef MELONADE_DEBUG_OVERRIDES
    if (debugOverrides.edgeMark >= 0)
        edgeMark = debugOverrides.edgeMark;
    if (debugOverrides.glSeams >= 0)
        glSeams = debugOverrides.glSeams;
    if (debugOverrides.threaded2d >= 0)
        threaded2d = debugOverrides.threaded2d == 1;
    if (debugOverrides.hiresCapture >= 0)
        hiresCapture = debugOverrides.hiresCapture == 1;
    if (debugOverrides.filter2d >= 0)
        filter2d = debugOverrides.filter2d;
#endif
    // Runs between frames, so the 2D thread can start or stop right away
    nds->GPU.SetThreaded2D(threaded2d);
    // Only the OpenGL and compute renderers use it (the core ignores it for software), and a change drops the hi-res copies
    nds->GPU.SetHiresCapture(hiresCapture);
    // Only the compositor reads it, at the next Blit, and it does nothing for software
    nds->GPU.Filter2D = filter2d;
    // Read by the OpenGL and compute renderers at their next frame; software always marks edges
    nds->GPU.GLEdgeMark = edgeMark;
    // Read by the OpenGL renderer as each frame starts (a change draws the frame again); software and compute ignore it
    nds->GPU.GLSeams = glSeams;
    // Only the OpenGL and compute renderers can draw the in-between scenes or the GPU 2D shadow, so software doesn't pay for them
    bool isGpuRenderer = currentRenderer == Renderer::OpenGl || currentRenderer == Renderer::Compute;

    // "Sharper rotated 2D": shadow mode 1 from 2x up to the scale the compositor still draws sharp (MaxSharpAffineScale).
    isShadow2DOverridden = false;
    shadow2DWide = 0;
    bool isSharpAffineCapLifted = false;
#ifdef MELONADE_DEBUG_OVERRIDES
    // debug.melonade.gpu2d already set the mode for this game and it stays through renderer and setting changes.
    isShadow2DOverridden = debugOverrides.gpu2d >= 0;
    shadow2DWide = debugOverrides.gpu2dWide;
    // gpu2daffine -1 lifts the compositor's cap, so the setting runs above it too
    isSharpAffineCapLifted = debugOverrides.gpu2dAffine < 0;
#endif
    bool isShadow2DScale = renderScale >= 2 && (renderScale <= Shadow2D::MaxSharpAffineScale || isSharpAffineCapLifted);
    // Smooth 2D edges wins when both are on, since the shadow's lines would lose its smoothing.
    bool wantsShadow2D = configuration->sharperRotated2d && filter2d == 0 && isGpuRenderer && isShadow2DScale;
    shadow2DSettingMode = wantsShadow2D ? 1 : 0;
    // WideMelon Gen 4 battles use the shadow too, in mode 3 without the setting; Smooth 2D edges wins here as well.
    canShadow2DWideBattles = filter2d == 0 && isGpuRenderer && gameState.hasWideBattles();
    // The field edge carry (applyShadow2DMode) has the battles' limits: only the GL compositor draws it, and Smooth 2D edges wins
    canWideField = filter2d == 0 && isGpuRenderer && gameState.hasWideField();
    // White 2's weather in the wings is drawn only by the GL compositor, so Smooth 2D edges can stay on.
    canWideWeather = isGpuRenderer && gameState.hasWideWeather();

    bool isHalfCameraOverridden = false;
#ifdef MELONADE_DEBUG_OVERRIDES
    // DebugProperties::apply already set the mode for this game, and it stays through renderer changes
    isHalfCameraOverridden = debugOverrides.halfCamera >= 0;
#endif
    // Also between frames
    if (!isHalfCameraOverridden)
        nds->GPU.GPU3D.SetHalfCameraSmoothing(configuration->framePacingSmooth30Fps && isGpuRenderer);

    applyAdaptive3DMode(adaptive3D);
}

void MelonInstance::applyShadow2DMode()
{
    // Polled only for Gen 4 games with a wide top screen; wide as shown, since the sun guard also widens the render.
#ifdef __ANDROID__
    bool isWideBattle = gameState.updateWideBattle(wideViewWidth > 256);
#else
    // The desktop's --no-wide-battles reads every top screen as 256 wide here, which leaves the battles at the edge
    bool isWideBattle = gameState.updateWideBattle(wideViewWidth > 256 && debugOverrides.wideBattles != 0);
#endif
    if (!isShadow2DOverridden)
    {
        // Mode 3 only around a battle with a wide top screen; gpu2dwide rides along and wins over the battle's modes.
        int mode = shadow2DSettingMode ? shadow2DSettingMode : (canShadow2DWideBattles && isWideBattle ? 3 : 0);
        int currentMode = nds->GPU.Shadow2D ? nds->GPU.Shadow2D->Mode : 0;
        // Only on change, because SetShadow2D resets the recorder and leaves that frame's 2D on the CPU.
        if (mode != currentMode)
        {
            nds->GPU.SetShadow2D(mode, false, false, shadow2DWide);
#ifdef MELONADE_DEBUG_OVERRIDES
            if (nds->GPU.Shadow2D)
                nds->GPU.Shadow2D->AffineDebug = debugOverrides.gpu2dAffine;
#endif
        }
    }
    // After the mode, which drops them while the shadow is off; nothing outside a battle
    gameState.applyWideBattle(nds);

    // Field edge carry changes only the 2D lines' control words and the wings, so the shadow and output cap stay.
#ifdef __ANDROID__
    bool isWideField = gameState.updateWideField(canWideField && wideViewWidth > 256);
#else
    // The desktop's --no-wide-field reads every top screen as 256 wide here, which leaves the field's wings as in other games
    bool isWideField = gameState.updateWideField(canWideField && wideViewWidth > 256 && debugOverrides.wideField != 0);
#endif
    nds->GPU.SetWideFieldEdges(isWideField);

    // White 2 weather in the wings: wideweather 0 turns it off, 1 skips the weather check; only while output is wide.
    int wideWeatherSwitch = nds->GPU.WideWeather;
    bool isOutputWide = wideViewWidth > 256 && nds->GPU.GetRenderer3D().GetOutputWidth() > 256;
    nds->GPU.SetWideWeather(gameState.updateWideWeather(nds, canWideWeather && isOutputWide && wideWeatherSwitch != 0, wideWeatherSwitch != 1));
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

void MelonInstance::applyAdaptive3DMode(int mode)
{
    if (mode == adaptive3DMode)
        return;
    adaptive3DMode = mode;
    // A forced divisor applies from the next frame; off and auto start at full rate
    nds->GPU.Adaptive3D = mode >= 2 ? mode : 1;
    adaptive3DController.reset();
    adaptive3DLogFrames = 0;
    nds->GPU.Adaptive3DCount = {};
}

void MelonInstance::runAdaptive3D(int64_t workNs, int64_t budgetNs, bool isSteady)
{
    int mode = adaptive3DMode;
    melonDS::GPU& gpu = nds->GPU;
    if (mode >= 2)
    {
        // Forced, during fast-forward too; set every frame so nothing the core resets can drop it
        gpu.Adaptive3D = mode;
        if (isSteady)
            adaptive3DController.noteWork(workNs, budgetNs);
    }
    else if (isSteady)
    {
        gpu.Adaptive3D = adaptive3DController.update(workNs, budgetNs);
    }
    else
    {
        adaptive3DController.reset();
        gpu.Adaptive3D = 1;
    }

    if (++adaptive3DLogFrames < 60)
        return;
    adaptive3DLogFrames = 0;
    Adaptive3DController::Stats stats = adaptive3DController.takeStats();
#ifndef MELONADE_DEBUG_TOOLS
    // Release builds log this only to the debug log, so logcat is not written every second.
    if (!DebugLog::isEnabled())
    {
        gpu.Adaptive3DCount = {};
        return;
    }
#endif
    const auto& counts = gpu.Adaptive3DCount;
    // the guards that refused, as name:count for the ones that did (melonDS::AdaptiveWhy_* order)
    static constexpr const char* whyNames[melonDS::AdaptiveWhy_Count] = {
        "line", "targets", "seams", "needsdepth", "sun", "textures", "depthwanted", "keep", "captured", "armed", "halfcam",
        "old", "force",
    };
    char why[256] = "-";
    size_t whyLen = 0;
    for (int i = 0; i < melonDS::AdaptiveWhy_Count; i++)
    {
        if (counts.Why[i] == 0 || whyLen >= sizeof(why))
            continue;
        int n = snprintf(why + whyLen, sizeof(why) - whyLen, "%s%s:%u", whyLen ? "," : "", whyNames[i], counts.Why[i]);
        if (n > 0)
            whyLen += static_cast<size_t>(n);
    }
    LOG_INFO_QUEUED(LOG_TAG_DEBUG, "ADAPT3D mode=%d div=%d over=%u maxwork_ms=%.1f ups=%u downs=%u renders=%u skipped=%u flushes=%u refused=%u late=%u why=%s",
                    mode, gpu.Adaptive3D, stats.overFrames, stats.maxWorkNs / 1e6, stats.ups, stats.downs, counts.Renders, counts.Skipped,
                    counts.Flushes, counts.Refused, counts.Late, why);
    gpu.Adaptive3DCount = {};
}

void MelonInstance::applyDynamicResMode(int mode, int adaptive3D, int userScale, bool isNewRenderer)
{
    // One at a time with adaptive 3D, and only OpenGL changes its scale cheaply
    if (mode > 0 && (adaptive3D != 0 || currentRenderer != Renderer::OpenGl))
    {
        bool shouldLog = !isDynResIgnoredLogged;
#ifndef MELONADE_DEBUG_TOOLS
        // Without the debug tools only while the debug log records, as the DYNRES line, so a release build with the setting on and another
        // renderer doesn't write to logcat
        shouldLog = shouldLog && DebugLog::isEnabled();
#endif
        if (shouldLog)
        {
            LOG_INFO(LOG_TAG_DEBUG, "DYNRES ignored: adaptive 3D mode %d, renderer %d (it needs adaptive 3D off and OpenGL)", adaptive3D,
                     static_cast<int>(currentRenderer));
            isDynResIgnoredLogged = true;
        }
        mode = 0;
    }
    // As the controller keeps it, so a scale out of its range doesn't start it over at every call
    userScale = std::clamp(userScale, 1, DynamicResController::MAX_SCALE);
    if (mode == dynResMode && userScale == dynResController.getUserScale() && !isNewRenderer)
        return;
    dynResMode = mode;
    dynResController.reset(userScale);
    dynResScale = dynResController.getScale();
    dynResFlipFrames = 0;
    dynResLogFrames = 0;
    dynResMaxSwitchNs = 0;
}

void MelonInstance::runDynamicRes(int64_t workNs, int64_t budgetNs, bool isSteady)
{
    // Frames not paced at normal speed leave the scale where it is, so fast-forward doesn't switch it
    if (isSteady)
    {
        int scale = dynResScale;
        if (dynResMode == 2)
        {
            dynResController.noteWork(workNs, budgetNs);
            if (++dynResFlipFrames >= DYNRES_FLIP_FRAMES)
            {
                dynResFlipFrames = 0;
                int userScale = dynResController.getUserScale();
                scale = scale == userScale ? dynResController.getFloorScale() : userScale;
            }
        }
        else
        {
            scale = dynResController.update(workNs, budgetNs);
        }
        // Through updateRenderer() before the next frame, as a setting change goes
        if (scale != dynResScale)
        {
            dynResScale = scale;
            isDynResSwitchPending = true;
            isRenderConfigurationDirty = true;
        }
    }

    if (++dynResLogFrames < 60)
        return;
    dynResLogFrames = 0;
    DynamicResController::Stats stats = dynResController.takeStats();
    int64_t maxSwitchNs = dynResMaxSwitchNs;
    dynResMaxSwitchNs = 0;
#ifndef MELONADE_DEBUG_TOOLS
    // Without the debug tools the line goes only into the recorded debug log, as runAdaptive3D's ADAPT3D line
    if (!DebugLog::isEnabled())
        return;
#endif
    LOG_INFO_QUEUED(LOG_TAG_DEBUG, "DYNRES mode=%d scale=%d user=%d floor=%d over=%u maxwork_ms=%.1f downs=%u ups=%u switch_ms=%.2f", dynResMode,
                    dynResScale, dynResController.getUserScale(), dynResController.getFloorScale(), stats.overFrames, stats.maxWorkNs / 1e6,
                    stats.downs, stats.ups, maxSwitchNs / 1e6);
}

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

bool MelonInstance::runLuaFrame()
{
    bool hasFrameRun = false;
    if (luaEngine.isActive())
    {
        isLuaInputActive = true;

        PackedTouch touch = PackedTouch::unpack(userTouch.load());
        LuaUserInput userInput = {
            .held = (~inputMask.load() & LuaKey::BUTTONS) | (touch.isDown ? LuaKey::TOUCH : 0),
            .touchX = touch.x,
            .touchY = touch.y,
        };
        LuaInputOverride inputOverride = luaEngine.runFrame(frame, userInput);
        hasFrameRun = true;

        // A script may have been switched off during the call, and if none is left the player's input is restored below
        if (luaEngine.isActive())
        {
            u32 held = (userInput.held & ~inputOverride.release) | inputOverride.press;
            nds->SetKeyMask(~held & LuaKey::BUTTONS);
            if (held & LuaKey::TOUCH)
            {
                if (inputOverride.hasTouchPosition)
                    nds->TouchScreen(inputOverride.touchX, inputOverride.touchY);
                else
                    nds->TouchScreen(userInput.touchX, userInput.touchY);
            }
            else
            {
                nds->ReleaseScreen();
            }
            return true;
        }
    }

    // No script left, so the UI thread applies the input again (its last changes may have been skipped while the flag was set)
    isLuaInputActive = false;
    nds->SetKeyMask(inputMask.load());
    PackedTouch touch = PackedTouch::unpack(userTouch.load());
    if (touch.isDown)
        nds->TouchScreen(touch.x, touch.y);
    else
        nds->ReleaseScreen();
    return hasFrameRun;
}

void MelonInstance::saveRewindState(RewindSaveState* rewindSaveState)
{
    Savestate* savestate = new Savestate(rewindSaveState->buffer, rewindSaveState->bufferSize, true);
    // The core reports success for a state that didn't fit its buffer, with Error set and no length written
    if (saveState(savestate) && !savestate->Error)
    {
        rewindSaveState->bufferContentSize = savestate->Length();
        // The GL renderers' screenshot is still on its way (see finishRewindScreenshot())
        if (screenshotRenderer->isScreenshotReadbackPending())
            pendingRewindScreenshotFrame = rewindSaveState->frame;
        else
            memcpy(rewindSaveState->screenshot, screenshotRenderer->getScreenshot(), rewindSaveState->screenshotSize);
    }
    else
    {
        // 0, as GbaCore::captureRewindState() does, so a load refuses the entry rather than reading a partial state or the buffer's
        // older contents
        rewindSaveState->bufferContentSize = 0;
    }

    delete savestate;
}

}