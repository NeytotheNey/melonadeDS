#include "GbaCore.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include <mgba/core/cheats.h>
#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/core/interface.h>
#include <mgba/core/log.h>
#include <mgba/internal/arm/decoder.h>
#include <mgba/internal/defines.h>
#include <mgba/internal/gba/cheats.h>
#include <mgba/internal/gba/dma.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/serialize.h>
#include <mgba-util/audio-buffer.h>
#include <mgba-util/vfs.h>

#include "GbaStateFile.h"
#include "MelonLog.h"
#include "Platform.h"
#include "debug/DebugLog.h"
#include "renderer/GpuFence.h"

using namespace melonDS;

extern "C"
{
void __real_ARMDecodeThumb(uint16_t opcode, struct ARMInstructionInfo* info);

// Only mGBA's wait loop search (_analyzeForIdleLoop) decodes in this build. It takes the register list of a PUSH, POP, LDM or STM for one
// register and writes past its array, so those are shown to it as a branch it does not follow, which ends the search in that loop
void __wrap_ARMDecodeThumb(uint16_t opcode, struct ARMInstructionInfo* info)
{
    __real_ARMDecodeThumb(opcode, info);
    if (info->operandFormat & ARM_OPERAND_MEMORY_1)
        info->branchType = ARM_BRANCH_INDIRECT;
}
}

namespace MelonDSAndroid
{

static_assert(sizeof(mColor) == 4, "mGBA must be built with 32-bit color, which the frame upload expects");

// mGBA's log lines go through the core message budgets; debug lines are dropped
static void logGbaMessage(struct mLogger*, int category, enum mLogLevel level, const char* format, va_list args)
{
    Platform::LogLevel ourLevel;
    switch (level)
    {
    case mLOG_FATAL:
    case mLOG_ERROR:
        ourLevel = Platform::LogLevel::Error;
        break;
    case mLOG_WARN:
        ourLevel = Platform::LogLevel::Warn;
        break;
    case mLOG_INFO:
        // a game can start hundreds of DMA transfers a second, and each one is a line
        ourLevel = category == _mLOG_CAT_GBA_DMA ? Platform::LogLevel::Debug : Platform::LogLevel::Info;
        break;
    case mLOG_STUB:
    case mLOG_GAME_ERROR:
        ourLevel = Platform::LogLevel::Debug;
        break;
    default:
        return;
    }
    DebugLog::logCoreMessage(ourLevel, format, args);
}

// A callback table without state; mGBA keeps a pointer to it, so it lives as long as the process
static struct mLogger gbaLogger = { logGbaMessage, nullptr };

// The platform layer's file access (content URIs included) as an mGBA file; the platform's FileHandle is a FILE* on Android
static struct VFile* openFileDescriptor(const std::string& path)
{
    Platform::FileHandle* file = Platform::OpenFile(path, Platform::FileMode::Read);
    if (!file)
        return nullptr;

    int fd = dup(fileno(reinterpret_cast<FILE*>(file)));
    Platform::CloseFile(file);
    // VFileFromFD closes the descriptor itself when it fails
    return VFileFromFD(fd);
}

// The achievements manager's peek (RetroAchievementsManager::MemoryPeek); [context] is the core's memory view
static bool peekMemoryView(void* context, unsigned address, unsigned numBytes, unsigned& value)
{
    return peekGbaMemory(*static_cast<const GbaMemoryView*>(context), address, numBytes, value);
}

// Only a game write sets its dirty flag; mGBA growing or padding the save memory on a read does not
static struct GBASavedata& liveSavedata(struct mCore* core)
{
    return static_cast<struct GBA*>(core->board)->memory.savedata;
}

// mGBA takes an EEPROM for 512 bytes and a Flash for 64 KiB until the game goes past that: the size such a chip then gets, or 0 for a type that stays
static size_t grownSaveSize(enum GBASavedataType type)
{
    if (type == GBA_SAVEDATA_EEPROM512)
        return GBA_SIZE_EEPROM;
    return type == GBA_SAVEDATA_FLASH512 ? GBA_SIZE_FLASH1M : 0;
}

static bool readSave(const std::string& path, long maxBytes, std::vector<u8>& data)
{
    Platform::FileHandle* file = Platform::OpenFile(path, Platform::FileMode::Read);
    if (!file)
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: cannot open the save %s", path.c_str());
        return false;
    }

    u64 length = Platform::FileLength(file);
    if (length > (u64) maxBytes)
    {
        // Bigger than any GBA save, so left untouched; a smaller DS save gets through, and SaveFileClash keeps it out
        LOG_ERROR(LOG_TAG_CORE, "GBA: the save %s has %llu bytes, more than a GBA save", path.c_str(), (unsigned long long) length);
        Platform::CloseFile(file);
        return false;
    }

    data.resize(length);
    bool isRead = length == 0 || Platform::FileRead(data.data(), length, 1, file) == 1;
    Platform::CloseFile(file);
    if (!isRead)
        LOG_ERROR(LOG_TAG_CORE, "GBA: cannot read the save %s", path.c_str());
    return isRead;
}

GbaCore::GbaCore(u32* screenshotBuffer, bool rewindEnabled, int rewindLengthSeconds, int rewindCaptureSpacingSeconds, std::shared_ptr<MelonEventMessenger> eventMessenger) :
    initialRewindSettings { rewindEnabled, rewindLengthSeconds, rewindCaptureSpacingSeconds },
    screenshotBuffer(screenshotBuffer),
    retroAchievementsManager(peekMemoryView, &memoryView),
    eventMessenger(std::move(eventMessenger))
{
    mLogSetDefaultLogger(&gbaLogger);
    videoBuffer.resize(SCREEN_WIDTH * SCREEN_HEIGHT);
    uploadBuffer.resize(SCREEN_WIDTH * SCREEN_HEIGHT);
    audioChunk.resize(AUDIO_CHUNK_FRAMES * 2);
}

GbaCore::~GbaCore()
{
    // Normally done in stop(); before unloadROM(), since a script's on_unload() can call the API, which uses mGBA
    luaEngine.stop();
    if (core)
    {
        // The game's last writes can still be in mGBA's dirty wait, and unloadROM() closes the in-memory save
        writePendingGameSave();
        wideView.turnOff();
        core->unloadROM(core);
        mCoreConfigDeinit(&core->config);
        core->deinit(core);
    }
    // Its destructor writes what is still pending
    saveWriter = nullptr;

    frameQueue.clear();
}

bool GbaCore::loadRom(const std::string& romPath, const std::string& savePath)
{
    if (core)
        return false;

    std::vector<u8> saveData;
    if (!readSave(savePath, MAX_SAVE_BYTES, saveData))
        return false;

    struct VFile* rom = openFileDescriptor(romPath);
    if (!rom)
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: cannot open the ROM %s", romPath.c_str());
        return false;
    }

    struct mCore* newCore = mCoreCreate(mPLATFORM_GBA);
    if (!newCore || !newCore->init(newCore))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: mGBA core init failed");
        // mCoreCreate() mallocs the core, and only deinit() of an initialized core frees it
        free(newCore);
        rom->close(rom);
        return false;
    }

    // Defaults only, no config file: mGBA has no default volume, so without one the sound is silent
    mCoreInitConfig(newCore, nullptr);
    struct mCoreOptions defaults = {};
    // The built-in BIOS runs either way; true only makes every reset look for gba_bios.bin in mGBA's config folder
    defaults.useBios = false;
    defaults.volume = 0x100;
    mCoreConfigLoadDefaults(&newCore->config, &defaults);
    // Finds the loop a game waits for the next frame in and skips it; without this, only games in mGBA's list get that (Emerald, not FireRed)
    mCoreConfigSetDefaultValue(&newCore->config, "idleOptimization", "detect");
    // Not mCoreLoadForeignConfig(): its folder mapping looks up and creates mGBA's config folder on disk
    mCoreConfigMap(&newCore->config, &newCore->opts);
    newCore->loadConfig(newCore, &newCore->config);
    newCore->setVideoBuffer(newCore, reinterpret_cast<mColor*>(videoBuffer.data()), SCREEN_WIDTH);

    if (!newCore->loadROM(newCore, rom))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: mGBA did not take the ROM %s", romPath.c_str());
        rom->close(rom);
        mCoreConfigDeinit(&newCore->config);
        newCore->deinit(newCore);
        return false;
    }

    struct VFile* save = VFileMemChunk(saveData.empty() ? nullptr : saveData.data(), saveData.size());
    if (!save || !newCore->loadSave(newCore, save))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: mGBA did not take the save %s", savePath.c_str());
        if (save)
            save->close(save);
        newCore->unloadROM(newCore);
        mCoreConfigDeinit(&newCore->config);
        newCore->deinit(newCore);
        return false;
    }

    struct mCoreCallbacks callbacks = {};
    callbacks.context = this;
    callbacks.savedataUpdated = onSavedataUpdated;
    newCore->addCoreCallbacks(newCore, &callbacks);
    newCore->reset(newCore);

    core = newCore;
    core->checksum(core, &romCrc32, mCHECKSUM_CRC32);
    wideView.attach(core, romCrc32);
    if (BattleNetworkCompanion::isKnown(romCrc32))
    {
        size_t romSize = 0;
        const void* gameRom = core->getMemoryBlock(core, GBA_REGION_ROM0, &romSize);
        companion = std::make_shared<BattleNetworkCompanion>(romCrc32, static_cast<const u8*>(gameRom), gameRom ? romSize : 0);
    }
    saveFile = save;
    saveWriter = std::make_unique<SaveManager>(savePath);

    // mGBA maps both at init and frees them only at deinit, so they stay valid for the core's life
    static_assert(GBA_SIZE_IWRAM == 0x8000 && GBA_SIZE_EWRAM == 0x40000, "GbaMemoryPeek reads 32 KiB of IWRAM and 256 KiB of EWRAM");
    size_t regionSize = 0;
    memoryView.iwram = static_cast<const u8*>(core->getMemoryBlock(core, GBA_REGION_IWRAM, &regionSize));
    memoryView.ewram = static_cast<const u8*>(core->getMemoryBlock(core, GBA_REGION_EWRAM, &regionSize));

    maxStateSize = GbaStateFile::fileSize(core->stateSize(core), MAX_SAVE_BYTES, MAX_PROGRESS_BYTES);
    alignedState.resize((core->stateSize(core) + sizeof(u64) - 1) / sizeof(u64));
    rewindManager = std::make_unique<RewindManager>(initialRewindSettings.enabled, initialRewindSettings.lengthSeconds, initialRewindSettings.captureSpacingSeconds,
        maxStateSize, SCREENSHOT_BYTES);

    struct mGameInfo info = {};
    core->getGameInfo(core, &info);
    LOG_INFO(LOG_TAG_CORE, "GBA: loaded '%.12s' (%.4s), save %zu bytes", info.title, info.code, saveData.size());
    return true;
}

void GbaCore::start()
{
    luaEngine.start(this, eventMessenger);
}

u32 GbaCore::runFrame(int64_t presentDueTimeNs)
{
    if (rewindManager->HasPendingSettings()) [[unlikely]]
        rewindManager->ApplyPendingSettings();
    if (hasPendingCheats.load(std::memory_order_acquire)) [[unlikely]]
        applyPendingCheats();
    wideView.applyRequest(videoBuffer.data());

    u32 keys = pressedKeys.load(std::memory_order_relaxed);
    bool hasLuaFrameRun = false;
    if (luaEngine.isActive()) [[unlikely]]
    {
        LuaUserInput userInput = { .held = keys & GBA_KEYS };
        LuaInputOverride inputOverride = luaEngine.runFrame(frame, userInput);
        hasLuaFrameRun = true;
        // A script switched off during the call leaves the player's keys
        if (luaEngine.isActive())
            keys = ((userInput.held & ~inputOverride.release) | inputOverride.press) & GBA_KEYS;
    }

    core->setKeys(core, keys);
    core->runFrame(core);
    if (companion) [[unlikely]]
        companion->update(wideView.getVideoMemory());
    resampleAudio();
    updateAchievements();
    // on_frame_end() also draws; endFrame() must follow every Lua frame, so a stopped script's drawings go away
    if (hasLuaFrameRun) [[unlikely]]
        luaEngine.endFrame();
    pushFrame(presentDueTimeNs);

    if (isSaveUpdated) [[unlikely]]
    {
        isSaveUpdated = false;
        writeSave();
    }
    bool isSaveDirty = liveSavedata(core).dirty != mSAVEDATA_DIRT_NONE;
    // After writeSave(), so areSavesPending() always sees one of the two
    isSaveSettling.store(isSaveDirty, std::memory_order_release);
    // mGBA keeps the flag set until the game left its save alone for 15 frames
    saveWriter->CountFrame(isSaveDirty);
    // A game that writes all the time never does, so its save is taken as it is now and then
    dirtySaveFrames = isSaveDirty ? dirtySaveFrames + 1 : 0;
    if (dirtySaveFrames == 1) [[unlikely]]
        saveDirtySince = std::chrono::steady_clock::now();
    if (dirtySaveFrames > SaveManager::MAX_PENDING_FRAMES && std::chrono::steady_clock::now() - saveDirtySince >= SaveManager::MIN_PENDING_TIME) [[unlikely]]
    {
        dirtySaveFrames = 0;
        writePendingGameSave();
    }

    if (isScreenshotRequested.load(std::memory_order_acquire)) [[unlikely]]
        writeScreenshot();

    frame++;
    rewindManager->PrepareNextRewindSaveState();
    if (rewindManager->ShouldCaptureState(frame)) [[unlikely]]
        captureRewindState();
    return LINES_PER_FRAME;
}

void GbaCore::stop()
{
    luaEngine.stop();

    std::lock_guard lock(screenshotLock);
    isStopped = true;
    screenshotDone.notify_all();
}

void GbaCore::reset()
{
    // Settled first: the reset re-inits the clock and the frame counter, and mGBA's cleanup would then write a zeroed clock
    writePendingGameSave();
    core->reset(core);
    wideView.reset();
    rewindManager->Reset();
    retroAchievementsManager.Reset();
    luaEngine.notifyReset();
}

void GbaCore::pressKey(u32 key)
{
    // The DS lid and touch bits have no GBA key
    if (key < 10)
        pressedKeys.fetch_or(1u << key, std::memory_order_relaxed);
}

void GbaCore::releaseKey(u32 key)
{
    if (key < 10)
        pressedKeys.fetch_and(~(1u << key), std::memory_order_relaxed);
}

const GbaMemoryView& GbaCore::refreshMemoryView()
{
    // At offset 0, as mGBA's libretro core maps it for the sets; mGBA re-maps it on type detection, growth and state load
    size_t saveSize = 0;
    memoryView.save = static_cast<const u8*>(core->getMemoryBlock(core, GBA_REGION_SRAM_MIRROR, &saveSize));
    memoryView.saveSize = memoryView.save ? saveSize : 0;
    return memoryView;
}

void GbaCore::updateAchievements()
{
    refreshMemoryView();
    retroAchievementsManager.FrameUpdate();

    if (frame % RICH_PRESENCE_FRAMES == 0) [[unlikely]]
    {
        std::array<char, RICH_PRESENCE_CHARS> text {};
        retroAchievementsManager.FormatRichPresence(text.data(), text.size());
        std::lock_guard lock(richPresenceLock);
        richPresence = text;
    }
}

void GbaCore::setupAchievements(
    std::list<RetroAchievements::RAAchievement> achievements,
    std::list<RetroAchievements::RALeaderboard> leaderboards,
    std::optional<std::string> richPresenceScript
)
{
    size_t achievementCount = achievements.size();
    size_t leaderboardCount = leaderboards.size();
    bool isRead = retroAchievementsManager.LoadAchievements(std::move(achievements));
    isRead = retroAchievementsManager.LoadLeaderboards(std::move(leaderboards)) && isRead;
    if (richPresenceScript)
        retroAchievementsManager.SetupRichPresence(*richPresenceScript);
    // After the new set is in, so the old set's text goes at the next refresh at the latest
    clearRichPresence();
    LOG_INFO(LOG_TAG_CORE, "GBA: RetroAchievements set of %zu achievements and %zu leaderboards%s, progress %zu bytes", achievementCount, leaderboardCount,
        isRead ? "" : ", not all read", retroAchievementsManager.GetProgressSize());
}

void GbaCore::unloadRetroAchievementsData()
{
    retroAchievementsManager.UnloadEverything();
    clearRichPresence();
}

void GbaCore::clearRichPresence()
{
    // Else the old text stays until the next RICH_PRESENCE_FRAMES, or the whole pause when the game is paused
    std::lock_guard lock(richPresenceLock);
    richPresence.fill('\0');
}

std::string GbaCore::getRichPresenceStatus()
{
    std::lock_guard lock(richPresenceLock);
    return std::string(richPresence.data(), strnlen(richPresence.data(), richPresence.size()));
}

std::vector<RetroAchievements::RARuntimeAchievement> GbaCore::getRuntimeAchievements()
{
    return retroAchievementsManager.GetRuntimeAchievements();
}

void GbaCore::onSavedataUpdated(void* context)
{
    static_cast<GbaCore*>(context)->isSaveUpdated = true;
}

// One set per cheat, so autodetect fixes the code type for that cheat only; null when mGBA refuses a line
static struct mCheatSet* readCheat(struct mCheatDevice* device, const std::string& code, size_t maxLines, size_t maxLineChars)
{
    size_t lineCount = std::count(code.begin(), code.end(), '\n') + 1;
    if (code.empty() || lineCount > maxLines)
        return nullptr;

    // createSet() copies the name, and none is allowed
    struct mCheatSet* set = device->createSet(device, nullptr);
    size_t start = 0;
    while (start <= code.size())
    {
        size_t end = code.find('\n', start);
        if (end == std::string::npos)
            end = code.size();
        std::string line = code.substr(start, end - start);
        if (line.size() > maxLineChars || !mCheatAddLine(set, line.c_str(), GBA_CHEAT_AUTODETECT))
        {
            mCheatSetDeinit(set);
            return nullptr;
        }
        start = end + 1;
    }
    return set;
}

// Two cheats with the same master code would each set a breakpoint at one address, and the second would keep the first's breakpoint as the game's opcode
static void shareCheatHook(struct mCheatDevice* device, struct mCheatSet* set)
{
    struct GBACheatSet* newSet = reinterpret_cast<struct GBACheatSet*>(set);
    if (!newSet->hook)
        return;

    for (size_t i = 0; i < mCheatSetsSize(&device->cheats); i++)
    {
        struct GBACheatSet* other = reinterpret_cast<struct GBACheatSet*>(*mCheatSetsGetPointer(&device->cheats, i));
        if (other->hook && other->hook->address == newSet->hook->address && other->hook->mode == newSet->hook->mode)
        {
            // The same reference counting as mGBA's copyProperties(), so the breakpoint goes on once and comes off with the last set
            if (--newSet->hook->refs == 0)
                free(newSet->hook);
            newSet->hook = other->hook;
            ++newSet->hook->refs;
            return;
        }
    }
}

void GbaCore::setCheats(std::vector<std::string> codes)
{
    std::lock_guard lock(pendingCheatsLock);
    pendingCheats = std::move(codes);
    hasPendingCheats.store(true, std::memory_order_release);
}

void GbaCore::applyPendingCheats()
{
    std::vector<std::string> codes;
    {
        std::lock_guard lock(pendingCheatsLock);
        codes.swap(pendingCheats);
        hasPendingCheats.store(false, std::memory_order_relaxed);
    }

    // mGBA makes and attaches the device on the first call, so a game without cheats never gets one
    if (codes.empty() && !cheatDevice)
        return;
    if (!cheatDevice)
        cheatDevice = core->cheatDevice(core);

    removeCheats();
    size_t count = std::min(codes.size(), MAX_CHEATS);
    int notRead = (int) (codes.size() - count);
    for (size_t i = 0; i < count; i++)
    {
        struct mCheatSet* set = readCheat(cheatDevice, codes[i], MAX_CHEAT_LINES, MAX_CHEAT_LINE_CHARS);
        if (!set)
        {
            notRead++;
            continue;
        }
        shareCheatHook(cheatDevice, set);
        // A set's ROM patches and RAM writes start at the next frame end, or at its hook
        mCheatAddSet(cheatDevice, set);
    }
    LOG_INFO(LOG_TAG_CORE, "GBA: %zu cheats on, %d not read", mCheatSetsSize(&cheatDevice->cheats), notRead);
}

void GbaCore::removeCheats()
{
    // Last first: overlapping ROM patches or hooks that are not shared each keep the value they replaced, and the list shrinks from its end
    for (size_t i = mCheatSetsSize(&cheatDevice->cheats); i > 0; i--)
    {
        struct mCheatSet* set = *mCheatSetsGetPointer(&cheatDevice->cheats, i - 1);
        // Disabled, the refresh puts the ROM back; mCheatDeviceClear() would leave the patches and breakpoints in place
        set->enabled = false;
        mCheatRefresh(cheatDevice, set);
        mCheatRemoveSet(cheatDevice, set);
        mCheatSetDeinit(set);
    }
}

void GbaCore::resampleAudio()
{
    struct mAudioBuffer* source = core->getAudioBuffer(core);
    size_t frames = mAudioBufferRead(source, audioChunk.data(), AUDIO_CHUNK_FRAMES);
    resampledAudio.clear();
    // The game sets the rate (32768 Hz at reset, up to 262144 Hz), so it is read after every frame
    resampler.process(audioChunk.data(), frames, core->audioSampleRate(core), OUTPUT_SAMPLE_RATE / requestedSkew.load(std::memory_order_relaxed), resampledAudio);
    writeAudioRing(resampledAudio.data(), (int) (resampledAudio.size() / 2));
}

void GbaCore::writeAudioRing(const s16* frames, int count)
{
    std::lock_guard lock(audioLock);
    for (int i = 0; i < count; i++)
    {
        audioRing[audioWriteFrame * 2] = frames[i * 2];
        audioRing[audioWriteFrame * 2 + 1] = frames[i * 2 + 1];
        audioWriteFrame = (audioWriteFrame + 1) % AUDIO_RING_FRAMES;
        // A full ring drops its oldest frame, as the DS output ring does
        if (audioWriteFrame == audioReadFrame)
            audioReadFrame = (audioReadFrame + 1) % AUDIO_RING_FRAMES;
    }
}

int GbaCore::readAudioOutput(s16* buffer, int length)
{
    std::lock_guard lock(audioLock);
    int read = 0;
    while (read < length && audioReadFrame != audioWriteFrame)
    {
        buffer[read * 2] = audioRing[audioReadFrame * 2];
        buffer[read * 2 + 1] = audioRing[audioReadFrame * 2 + 1];
        audioReadFrame = (audioReadFrame + 1) % AUDIO_RING_FRAMES;
        read++;
    }
    return read;
}

void GbaCore::setAudioOutputSkew(double skew)
{
    requestedSkew.store(skew, std::memory_order_relaxed);
}

int GbaCore::trimAudioOutput(int thresholdFrames, int keepFrames)
{
    std::lock_guard lock(audioLock);
    int fill = (audioWriteFrame - audioReadFrame + AUDIO_RING_FRAMES) % AUDIO_RING_FRAMES;
    int keep = std::max(keepFrames, 0);
    if (fill <= thresholdFrames || fill <= keep)
        return 0;

    audioReadFrame = (audioWriteFrame - keep + AUDIO_RING_FRAMES) % AUDIO_RING_FRAMES;
    return fill - keep;
}

int GbaCore::getAudioOutputBufferFill()
{
    std::lock_guard lock(audioLock);
    return (audioWriteFrame - audioReadFrame + AUDIO_RING_FRAMES) % AUDIO_RING_FRAMES;
}

// The presenter reads frames as BGRA and blends with alpha; mGBA gives RGB with flags of its own in the alpha byte
static void convertPixels(const u32* source, u32* target, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        u32 pixel = source[i];
        target[i] = 0xFF000000 | (pixel & 0x0000FF00) | ((pixel & 0x00FF0000) >> 16) | ((pixel & 0x000000FF) << 16);
    }
}

void GbaCore::pushFrame(int64_t presentDueTimeNs)
{
    convertPixels(videoBuffer.data(), uploadBuffer.data(), videoBuffer.size());
    int width = SCREEN_WIDTH, height = SCREEN_HEIGHT;
    const u32* pixels = uploadBuffer.data();
    u32* widePixels = wideView.draw(videoBuffer.data());
    bool isWide = widePixels != nullptr;
    if (isWide) [[unlikely]]
    {
        width = wideView.getWidth();
        height = wideView.getHeight();
        convertPixels(widePixels, widePixels, (size_t) width * height);
        pixels = widePixels;
    }

    Frame* renderFrame = frameQueue.beginRenderFrame(width, height, 0);
    renderFrame->topScreenWidth = width;
    renderFrame->topScreenMargin = (height - SCREEN_HEIGHT) / 2;
    renderFrame->topScreenGuard = {};
    renderFrame->viewOffsetX = isWide ? wideView.getOffsetX() : 0;
    renderFrame->viewOffsetY = isWide ? wideView.getOffsetY() : 0;
    renderFrame->oneScreenHeight = SCREEN_HEIGHT;
    renderFrame->setFlat();

    glBindTexture(GL_TEXTURE_2D, renderFrame->frameTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glBindTexture(GL_TEXTURE_2D, 0);

    // Lua drawings in the DS overlay's top screen, before the fence so they're presented with this frame; the presenter shows its first 240x160
    const LuaOverlay& luaOverlay = luaEngine.getOverlay();
    if (luaOverlay.hasDrawings() || renderFrame->overlayTexture) [[unlikely]]
    {
        TextureRows overlayRows[2] = { { luaOverlay.getRowStart(LuaOverlay::Top), luaOverlay.getRowEnd(LuaOverlay::Top) }, {} };
        frameQueue.updateOverlay(renderFrame, luaOverlay.getPixels(), LuaOverlay::kWidth, LuaOverlay::kHeight, overlayRows);
    }

    frameQueue.finishRenderFrame(renderFrame, presentDueTimeNs);
}

Frame* GbaCore::getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs)
{
    return frameQueue.getPresentFrame(deadline, vsyncTimeNs, dueToleranceNs, upcomingFrameDueNs);
}

void GbaCore::writeSave()
{
    ssize_t size = saveFile->size(saveFile);
    if (size <= 0 || size > MAX_SAVE_BYTES)
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: the save memory has %zd bytes, not written", size);
        return;
    }

    const u8* data = static_cast<const u8*>(saveFile->map(saveFile, (size_t) size, MAP_READ));
    if (!data)
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: cannot read the save memory, not written");
        return;
    }
    saveWriter->RequestFlush(data, (u32) size, 0, (u32) size);
    saveWriter->CheckFlush();
    saveFile->unmap(saveFile, const_cast<u8*>(data), (size_t) size);
}

void GbaCore::writePendingGameSave()
{
    struct GBASavedata& savedata = liveSavedata(core);
    if (!savedata.dirty)
        return;

    // What mGBA's cleanup (GBASavedataClean) does once a save settles; it checks the clock hardware itself
    GBASavedataRTCWrite(&savedata);
    savedata.dirty = mSAVEDATA_DIRT_NONE;
    writeSave();
    isSaveSettling.store(false, std::memory_order_release);
}

bool GbaCore::areSavesPending() const
{
    // The flag first, as it clears only once the save writer has the save
    return isSaveSettling.load(std::memory_order_acquire) || (saveWriter && saveWriter->IsPending());
}

std::string GbaCore::getFailedSavePath() const
{
    return saveWriter && saveWriter->HasFailed() ? saveWriter->GetPath() : "";
}

bool GbaCore::writeSaves()
{
    writePendingGameSave();
    return saveWriter->FlushSecondaryBuffer();
}

void GbaCore::setSavesHeld(bool held)
{
    if (saveWriter)
        saveWriter->SetHeld(held);
}

void GbaCore::hurrySaves()
{
    if (saveWriter)
        saveWriter->SetHurried();
}

bool GbaCore::isSaving()
{
    return saveWriter->IsChanging();
}

void GbaCore::setSavesHurriedByPause(bool hurried)
{
    if (hurried)
        saveWriter->SetHurriedByPause();
    else
        saveWriter->SetHeld(false);
}

std::optional<GbaCore::ClockData> GbaCore::readClockData()
{
    static_assert(sizeof(struct GBASavedataRTCBuffer) == sizeof(ClockData), "GbaCore copies mGBA's clock data as 16 bytes");
    // Where mGBA reads and writes it (GBASavedataRTCRead), for a cartridge mGBA gave a clock; a file with no save before it has none
    if (!(static_cast<struct GBA*>(core->board)->memory.hw.devices & HW_RTC))
        return std::nullopt;
    size_t offset = GBASavedataSize(&liveSavedata(core)) & ~(size_t) 0xFF;
    ClockData clock;
    if (offset == 0 || saveFile->size(saveFile) < (ssize_t) (offset + clock.size()))
        return std::nullopt;
    if (saveFile->seek(saveFile, offset, SEEK_SET) < 0 || saveFile->read(saveFile, clock.data(), clock.size()) != (ssize_t) clock.size())
        return std::nullopt;
    return clock;
}

void GbaCore::restoreStateSave(const u8* save, size_t length, bool isWhole, const std::optional<ClockData>& clock)
{
    // Never mGBA's mask, which frees saveFile or writes the .sav by itself (code-notes.md, "GBA core")
    struct GBASavedata& savedata = liveSavedata(core);
    size_t fileSize = (size_t) saveFile->size(saveFile);
    size_t grownSize = savedata.data ? grownSaveSize(savedata.type) : 0;
    if (savedata.data && length > GBASavedataSize(&savedata))
    {
        // The whole save of a chip mGBA still takes for a small one: its next growth keeps what a file of that size has
        if (length > fileSize)
        {
            // Growing can move the file's buffer
            size_t mappedSize = GBASavedataSize(&savedata);
            saveFile->unmap(saveFile, savedata.data, mappedSize);
            saveFile->truncate(saveFile, length);
            savedata.data = static_cast<u8*>(saveFile->map(saveFile, mappedSize, savedata.mapMode));
            savedata.currentBank = savedata.data;
        }
        saveFile->seek(saveFile, 0, SEEK_SET);
        if (saveFile->write(saveFile, save, length) != (ssize_t) length)
            LOG_ERROR(LOG_TAG_CORE, "GBA: the state's save memory was not taken whole");
        saveFile->truncate(saveFile, length);
    }
    else
    {
        // An old state can lack the rest of a save that had one, so what the file has past the state's part stays.
        // Else the file gets the state's size (deserializeState checked it): left longer, mGBA's next growth would skip its 0xFF fill.
        // A memory file keeps its buffer when it shrinks, so mGBA's mapped pointer stays valid.
        bool keepsRest = !isWhole && grownSize > 0 && fileSize >= grownSize;
        if (!keepsRest && length < fileSize)
            saveFile->truncate(saveFile, length);
        if (!core->savedataRestore(core, save, length, true))
            LOG_ERROR(LOG_TAG_CORE, "GBA: the state's save memory was not taken whole");
    }
    // After a load the clock data stays the file's, typed or not: a load restores the clock registers but not lastLatch
    if (clock)
        putClockData(*clock, length);
}

void GbaCore::putClockData(const ClockData& clock, size_t length)
{
    struct GBASavedata& savedata = liveSavedata(core);
    if (!savedata.data)
    {
        // No save type: mGBA reads it at the file's last 256-byte boundary, and nothing is mapped, so a plain write is safe
        size_t tail = length & 0xFF;
        size_t offset = length - tail;
        if (offset > 0 && (tail == 0 || tail == clock.size()) && saveFile->seek(saveFile, offset, SEEK_SET) >= 0)
            (void) saveFile->write(saveFile, clock.data(), clock.size());
        return;
    }

    // Typed: mGBA's own write, which re-maps the save if the file grows
    struct GBARTC& rtc = static_cast<struct GBA*>(core->board)->memory.hw.rtc;
    struct GBARTC stateRtc = rtc;
    memcpy(rtc.time, clock.data(), sizeof(rtc.time));
    rtc.control = clock[sizeof(rtc.time)];
    u64 lastLatch = 0;
    for (size_t i = 0; i < sizeof(u64); i++)
        lastLatch |= (u64) clock[sizeof(rtc.time) + 1 + i] << (8 * i);
    rtc.lastLatch = (time_t) lastLatch;
    GBASavedataRTCWrite(&savedata);
    rtc = stateRtc;
}

size_t GbaCore::serializeState(u8* buffer, size_t size)
{
    size_t coreLength = core->stateSize(core);
    // mGBA's own state leaves out the save memory, so a copy goes after it; mGBA mallocs the copy
    void* save = nullptr;
    size_t saveLength = core->savedataClone(core, &save);
    const void* saveData = save;
    // The file can have more than the chip mGBA takes it for so far; mGBA writes to the same memory
    size_t grownSize = grownSaveSize(liveSavedata(core).type);
    if (grownSize > 0 && saveFile->size(saveFile) >= (ssize_t) grownSize)
    {
        saveData = saveFile->map(saveFile, grownSize, MAP_READ);
        saveLength = grownSize;
    }

    // mGBA leaves the fields it does not use unwritten and reads one of them back (hw.unlCartFlags)
    if (size >= GbaStateFile::HEADER_SIZE + coreLength)
        memset(buffer + GbaStateFile::HEADER_SIZE, 0, coreLength);

    size_t length = 0;
    if (saveLength <= MAX_SAVE_BYTES && GbaStateFile::writeHeader(buffer, size, (u32) coreLength, (u32) saveLength, 0)
        && core->saveState(core, buffer + GbaStateFile::HEADER_SIZE))
    {
        if (saveLength > 0)
            memcpy(buffer + GbaStateFile::HEADER_SIZE + coreLength, saveData, saveLength);
        length = writeAchievementsProgress(buffer, size, coreLength, saveLength);
    }
    else
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: cannot save a state of %zu + %zu bytes into %zu", coreLength, saveLength, size);
    }
    free(save);
    return length;
}

size_t GbaCore::writeAchievementsProgress(u8* buffer, size_t size, size_t coreLength, size_t saveLength)
{
    size_t withoutProgress = GbaStateFile::fileSize(coreLength, saveLength, 0);
    size_t room = std::min(size - withoutProgress, MAX_PROGRESS_BYTES);
    size_t progressLength = retroAchievementsManager.SerializeProgress(buffer + withoutProgress, room);
    if (progressLength == 0)
    {
        // Over MAX_PROGRESS_BYTES or not serialized; the state then goes without progress, which a load resets. Nothing failed with no game in the handler
        if (!isProgressFailureLogged && retroAchievementsManager.IsSetLoaded())
        {
            LOG_ERROR(LOG_TAG_CORE, "GBA: the achievement progress did not fit %zu bytes or failed, so states have none", room);
            isProgressFailureLogged = true;
        }
        return withoutProgress;
    }
    // Fits, as the serialize checked the same room; a refusal writes nothing, so the header stays the one without progress
    if (!GbaStateFile::writeHeader(buffer, size, (u32) coreLength, (u32) saveLength, (u32) progressLength))
        return withoutProgress;
    return withoutProgress + progressLength;
}

bool GbaCore::deserializeState(const u8* data, size_t size)
{
    if (!loadStateFile(data, size))
        return false;

    luaEngine.notifyStateLoaded();
    return true;
}

bool GbaCore::loadStateFile(const u8* data, size_t size)
{
    GbaStateFile::Sections sections;
    if (!GbaStateFile::read(data, size, sections))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: not a GBA state of this version (%zu bytes)", size);
        return false;
    }
    if (sections.coreLength != core->stateSize(core) || sections.saveLength > MAX_SAVE_BYTES)
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: the state's parts do not fit this core (%zu, %zu bytes)", sections.coreLength, sections.saveLength);
        return false;
    }
    // A section can start at any offset, and mGBA's word loads can fault on an unaligned address on 32-bit ARM
    memcpy(alignedState.data(), sections.core, sections.coreLength);

    // A pending save reaches the .sav before the call returns, as on the DS, and its dirty wait cannot write the state's save later
    writePendingGameSave();
    if (!saveWriter->FlushSecondaryBuffer())
        LOG_ERROR(LOG_TAG_CORE, "GBA: the pending save was not written before the state load, the save writer retries it");

    // A typed state's save memory is its type's size, or the size a small chip grows to, as serializeState writes it; checked before mGBA changes anything
    struct GBASavedata stateSavedata = {};
    // The state stores the type as a byte, so "not known yet" (-1) reads back as 255
    stateSavedata.type = static_cast<enum GBASavedataType>(static_cast<int8_t>(reinterpret_cast<const struct GBASerializedState*>(alignedState.data())->savedata.type));
    size_t grownSize = grownSaveSize(stateSavedata.type);
    bool isGrownSave = grownSize > 0 && sections.saveLength == grownSize;
    if (stateSavedata.type != GBA_SAVEDATA_AUTODETECT && !isGrownSave && sections.saveLength != GBASavedataSize(&stateSavedata))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: the state's save memory has %zu bytes, not its type's %zu", sections.saveLength, GBASavedataSize(&stateSavedata));
        return false;
    }

    std::optional<ClockData> clock = readClockData();
    // mGBA checks the state (version, game, BIOS) before it changes anything
    if (!core->loadState(core, alignedState.data()))
    {
        LOG_ERROR(LOG_TAG_CORE, "GBA: mGBA refused the state");
        return false;
    }

    // An empty section keeps the current save memory
    if (sections.saveLength > 0)
        restoreStateSave(sections.save, sections.saveLength, sections.isSaveWhole, clock);
    wideView.jump(videoBuffer.data());

    // mGBA has changed the game by now, so a missing, too big or refused progress resets the achievements and the load goes on
    const u8* progress = sections.progressLength <= MAX_PROGRESS_BYTES ? sections.progress : nullptr;
    bool isLoaded = retroAchievementsManager.LoadProgress(progress, progress ? sections.progressLength : 0);
    // Without a set there is no progress to lose, as in every session without a login
    if (!isLoaded && retroAchievementsManager.IsSetLoaded())
    {
        if (sections.progressLength == 0)
            LOG_INFO(LOG_TAG_CORE, "GBA: the state has no achievement progress, so it is reset");
        else
            LOG_INFO(LOG_TAG_CORE, "GBA: the state's achievement progress (%zu bytes) does not fit the set loaded, so it is reset", sections.progressLength);
    }
    return true;
}

RewindWindow GbaCore::getRewindWindow()
{
    return RewindWindow {
        .currentFrame = frame,
        .rewindStates = rewindManager->GetRewindWindow(),
        .screenshotWidth = SCREEN_WIDTH,
        .screenshotHeight = SCREEN_HEIGHT,
    };
}

bool GbaCore::loadRewindState(RewindSaveState rewindSaveState)
{
    return restoreRewindState(rewindSaveState, *rewindManager, frame);
}

void GbaCore::captureRewindState()
{
    RewindSaveState* state = rewindManager->GetNextRewindSaveState(frame);
    if (!state)
        return;
    // 0 on failure, so the state cannot be loaded
    state->bufferContentSize = (u32) serializeState(state->buffer, state->bufferSize);
    // The frame just presented, as a slot screenshot has it
    if (state->screenshotSize >= SCREENSHOT_BYTES)
        copyScreenshot(reinterpret_cast<u32*>(state->screenshot));
    else
        memcpy(state->screenshot, uploadBuffer.data(), state->screenshotSize);
}

void GbaCore::setRewindSettings(bool enabled, int lengthSeconds, int captureSpacingSeconds)
{
    rewindManager->RequestSettings(enabled, lengthSeconds, captureSpacingSeconds);
}

bool GbaCore::takeScreenshot(int& width, int& height)
{
    std::unique_lock lock(screenshotLock);
    isScreenshotRequested.store(true, std::memory_order_release);
    screenshotDone.wait(lock, [this] { return !isScreenshotRequested.load(std::memory_order_relaxed) || isStopped; });

    width = SCREEN_WIDTH;
    height = SCREEN_HEIGHT;
    return !isStopped;
}

void GbaCore::writeScreenshot()
{
    if (screenshotBuffer)
        copyScreenshot(screenshotBuffer);

    std::lock_guard lock(screenshotLock);
    isScreenshotRequested.store(false, std::memory_order_relaxed);
    screenshotDone.notify_all();
}

void GbaCore::copyScreenshot(u32* pixels)
{
    copyScreen(pixels, luaDrawingsInScreenshots.load(std::memory_order_relaxed));
}

void GbaCore::copyScreen(u32* pixels, bool withDrawings)
{
    // uploadBuffer holds the frame just presented, top row first, in the BGRA order the app's screenshot reader expects
    memcpy(pixels, uploadBuffer.data(), SCREENSHOT_BYTES);
    const LuaOverlay& luaOverlay = luaEngine.getOverlay();
    if (withDrawings && luaOverlay.hasDrawings())
        blendOverlayScreen(luaOverlay, LuaOverlay::Top, pixels, SCREEN_WIDTH, SCREEN_HEIGHT);
}

void GbaCore::getLuaGameInfo(std::string& code, std::string& title)
{
    struct mGameInfo info = {};
    core->getGameInfo(core, &info);
    // mGBA pads both with zero bytes
    code.assign(info.code, strnlen(info.code, 4));
    title.assign(info.title, strnlen(info.title, 12));
}

// The scripts' rules on top of mGBA's own memory calls (code-notes.md, "Lua engine"); null when [address] may be read
static const char* refuseLuaRead(u32 address)
{
    // The same rule and text as on the DS, though mGBA's view has no side effect there
    if ((address & 0xFF000000) == 0x04000000)
        return "can't read I/O register %s: reads can change the emulated state";
    // A read there can make mGBA pick the save type or step an EEPROM read; nothing above it is mapped
    if (address >= 0x0D000000)
        return "can't read save memory %s: reads can change the save";
    return nullptr;
}

// Null when [address] may be written
static const char* refuseLuaWrite(u32 address)
{
    if (address >= 0x0D000000)
        return "can't write save memory %s: writes change the save file";
    // A store there reaches the cartridge hardware (clock, rumble, mapper) or is dropped
    if (address >= 0x08000000)
        return "can't write ROM %s: writes reach the cartridge hardware";
    // mGBA keeps only the low 24 bits of an I/O address with no mirrors of 0xB0-0xDF, and [address] is aligned to its size, so a write to these registers starts inside them
    u32 ioOffset = address & 0x00FFFFFF;
    if ((address & 0xFF000000) == 0x04000000 && ioOffset >= 0xB0 && ioOffset < 0xE0)
        return "can't write DMA register %s: a DMA transfer can reach the save and the cartridge";
    return nullptr;
}

const char* GbaCore::readLuaMemory(u32 address, int size, bool isArm7, u32& value)
{
    if (const char* error = refuseLuaRead(address))
        return error;

    // mGBA's view: no wait states, and BIOS reads are not locked
    switch (size)
    {
        case 1:
            value = core->rawRead8(core, address, -1);
            break;
        case 2:
            value = core->rawRead16(core, address, -1);
            break;
        default:
            value = core->rawRead32(core, address, -1);
            break;
    }
    return nullptr;
}

const char* GbaCore::writeLuaMemory(u32 address, int size, bool isArm7, u32 value)
{
    if (const char* error = refuseLuaWrite(address))
        return error;

    // The game's own store path, as mGBA's script engine writes between frames
    switch (size)
    {
        case 1:
            core->busWrite8(core, address, (u8) value);
            break;
        case 2:
            core->busWrite16(core, address, (u16) value);
            break;
        default:
            core->busWrite32(core, address, value);
            break;
    }
    return nullptr;
}

bool GbaCore::saveLuaState(std::vector<u8>& data)
{
    // Not zeroed, so only the pages the state writes are touched
    std::unique_ptr<u8[]> state(new u8[maxStateSize]);
    size_t length = serializeState(state.get(), maxStateSize);
    if (length == 0)
        return false;

    // A copy, so the slot holds only the state's bytes and not the largest state's capacity
    data.assign(state.get(), state.get() + length);
    return true;
}

bool GbaCore::loadLuaState(const std::vector<u8>& data)
{
    // A refused load leaves the game as it was, so no backup is needed; LuaEngine tells the scripts
    return loadStateFile(data.data(), data.size());
}

}
