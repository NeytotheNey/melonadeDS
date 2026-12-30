#ifndef GBACORE_H
#define GBACORE_H

#include <array>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "BattleNetworkCompanion.h"
#include "EmulatorCore.h"
#include "GbaAudioResampler.h"
#include "GbaMemoryPeek.h"
#include "GbaWideView.h"
#include "RewindManager.h"
#include "SaveManager.h"
#include "renderer/FrameQueue.h"
#include "retroachievements/RetroAchievementsManager.h"
#include "scripting/LuaEngine.h"

struct mCore;
struct VFile;
struct mCheatDevice;

namespace MelonDSAndroid
{

/** A Game Boy Advance game run by mGBA, one 240x160 screen. */
class GbaCore : public EmulatorCore, public LuaHost
{
public:
    /** [screenshotBuffer] holds at least 240x160 pixels and outlives the core; [eventMessenger] takes the Lua events. */
    GbaCore(melonDS::u32* screenshotBuffer, bool rewindEnabled, int rewindLengthSeconds, int rewindCaptureSpacingSeconds, std::shared_ptr<MelonEventMessenger> eventMessenger);
    ~GbaCore() override;

    /** Opens the ROM and its save through the app's file access, once before start(); false if either fails. */
    bool loadRom(const std::string& romPath, const std::string& savePath);

    void start() override;
    melonDS::u32 runFrame(int64_t presentDueTimeNs) override;
    void stop() override;
    void reset() override;
    void pressKey(melonDS::u32 key) override;
    void releaseKey(melonDS::u32 key) override;
    int readAudioOutput(melonDS::s16* buffer, int length) override;
    void setAudioOutputSkew(double skew) override;
    int trimAudioOutput(int thresholdFrames, int keepFrames) override;
    int getAudioOutputBufferFill() override;
    int getTargetFps() const override { return TARGET_FPS; }
    int getLinesPerFrame() const override { return LINES_PER_FRAME; }
    int64_t getFrameStartLeadNs() const override { return FRAME_START_LEAD_NS; }
    double getNativeFrameRate() const override { return NATIVE_FRAME_RATE; }
    Frame* getPresentationFrame(std::optional<std::chrono::time_point<std::chrono::steady_clock>> deadline, int64_t vsyncTimeNs, int64_t dueToleranceNs, int64_t upcomingFrameDueNs) override;
    void abortPresentationWait() override { frameQueue.abortPresentWait(); }
    uint64_t getNewestFrameSequence() override { return frameQueue.getNewestFrameSequence(); }
    size_t getMaxStateSize() const override { return maxStateSize; }
    size_t getMaxStateFileSize() const override { return maxStateSize + OTHER_SECTIONS_BYTES; }
    size_t serializeState(melonDS::u8* buffer, size_t size) override;
    bool deserializeState(const melonDS::u8* data, size_t size) override;
    melonDS::RewindWindow getRewindWindow() override;
    bool loadRewindState(melonDS::RewindSaveState rewindSaveState) override;
    // A rewind capture copies its screenshot at once, so none is ever pending
    void finishRewindScreenshot(bool wait) override {}
    /** Settles a game save still in mGBA's dirty wait as mGBA's cleanup does (clock data, then the write); emulator thread or while it is stopped. */
    void writePendingGameSave() override;
    bool isSaving() override;
    void setSavesHurriedByPause(bool hurried) override;
    bool takeScreenshot(int& width, int& height) override;
    LuaEngine& getLuaEngine() override { return luaEngine; }
    bool areSavesPending() const override;
    std::string getFailedSavePath() const override;
    bool writeSaves() override;
    void setSavesHeld(bool held) override;
    void hurrySaves() override;
    /** Any thread, after loadRom(): the rewind manager hands the settings to the emulator thread before its next frame. */
    void setRewindSettings(bool enabled, int lengthSeconds, int captureSpacingSeconds);
    /** Any thread: [codes], one cheat each with lines split by '\n', replace the cheats before the emulator thread's next frame, since mGBA has no locks; the latest list wins. */
    void setCheats(std::vector<std::string> codes);
    /** Any thread: whether slot and rewind pictures get the scripts' drawings. */
    void setLuaDrawingsInScreenshots(bool enabled) { luaDrawingsInScreenshots.store(enabled, std::memory_order_relaxed); }
    /** The CRC32 of the whole ROM, which keys the game's cheats. */
    melonDS::u32 getRomCrc32() const { return romCrc32; }
    /** EXPAND from the next frame, for a game GbaWideView::isKnown() knows: one-screen frames with [sideMargin] more columns at each side and [rowMargin] more rows above and below, their middle [offsetX] and [offsetY] game pixels right of and below the screen's; any thread. */
    void setWideView(bool enabled, int sideMargin, int rowMargin, int offsetX = 0, int offsetY = 0) { wideView.request(enabled, sideMargin, rowMargin, offsetX, offsetY); }
    /** The game's own screen as last presented, without EXPAND, into [pixels] (SCREEN_WIDTH x SCREEN_HEIGHT, BGRA); emulator thread. */
    void copyScreen(melonDS::u32* pixels, bool withDrawings);
    /** The GameState::Scene for the camera, GameState::Unknown while EXPAND is off; any thread. */
    int getWideScene() const { return wideView.getScene(); }
    /** The game's companion, or null for a game without one; any thread after loadRom(). */
    std::shared_ptr<BattleNetworkCompanion> getCompanion() const { return companion; }
    void setupAchievements(
        std::list<RetroAchievements::RAAchievement> achievements,
        std::list<RetroAchievements::RALeaderboard> leaderboards,
        std::optional<std::string> richPresenceScript
    ) override;
    void unloadRetroAchievementsData() override;
    /** The text the emulator thread formatted last, as reading game memory here could follow a save pointer mGBA has re-mapped. */
    std::string getRichPresenceStatus() override;
    std::vector<RetroAchievements::RARuntimeAchievement> getRuntimeAchievements() override;
    void setAchievementsProgressHandler(RetroAchievements::ProgressHandler* handler) override { retroAchievementsManager.SetProgressHandler(handler); }
    /** The memory as it is now, for the desktop's own achievements client; emulator thread, and only until mGBA runs again. */
    const GbaMemoryView& refreshMemoryView();

    // LuaHost, for the scripts; emulator thread, between frames
    System getLuaSystem() const override { return System::Gba; }
    void getLuaGameInfo(std::string& code, std::string& title) override;
    // The app knows no GBA game's scenes
    const char* getLuaScene() override { return nullptr; }
    const char* readLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32& value) override;
    const char* writeLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32 value) override;
    bool saveLuaState(std::vector<melonDS::u8>& data) override;
    bool loadLuaState(const std::vector<melonDS::u8>& data) override;

    static constexpr int OUTPUT_SAMPLE_RATE = 48000;
    // The same size as the DS output ring, which the output callback's fill targets are made for
    static constexpr int AUDIO_RING_FRAMES = 2048;
    static constexpr int SCREEN_WIDTH = 240;
    static constexpr int SCREEN_HEIGHT = 160;
    // The largest GBA save (Flash 1M) plus mGBA's 16 bytes of clock data; loadRom() refuses a bigger file
    static constexpr long MAX_SAVE_BYTES = 0x20000 + 16;

private:
    static constexpr size_t SCREENSHOT_BYTES = SCREEN_WIDTH * SCREEN_HEIGHT * 4;
    // Bit 0 (A) to bit 9 (L); a script's other LuaKey bits are dropped
    static constexpr melonDS::u32 GBA_KEYS = 0x3FF;
    static constexpr int TARGET_FPS = 60;
    // 228 scanlines of 1232 cycles, of which 160 are visible
    static constexpr int LINES_PER_FRAME = 228;
    // The pacer's grid is 0.5 ms after the vsync, so this starts frames 0.5 ms before it, ahead of the display threads the vsync wakes
    static constexpr int64_t FRAME_START_LEAD_NS = 1000000;
    // 16777216 Hz over 280896 cycles a frame
    static constexpr double NATIVE_FRAME_RATE = 16777216.0 / 280896.0;
    // The size of mGBA's sound buffer (AUDIO_BUFFER_SAMPLES), so one read empties it; a frame at the highest rate is 4389
    static constexpr int AUDIO_CHUNK_FRAMES = 0x4000;
    // Room in a state file for sections a later version adds, which this one skips
    static constexpr size_t OTHER_SECTIONS_BYTES = 1024 * 1024;
    // Limits on the cheat codes the app hands over
    static constexpr size_t MAX_CHEATS = 1000;
    static constexpr size_t MAX_CHEAT_LINES = 256;
    static constexpr size_t MAX_CHEAT_LINE_CHARS = 32;
    // A state's RetroAchievements progress over this is not written, and one in a file is not loaded; the largest set seen takes 787,040 bytes
    static constexpr size_t MAX_PROGRESS_BYTES = 4 * 1024 * 1024;
    // Rich presence is formatted once a second of game time, into a buffer of the size the DS uses
    static constexpr int RICH_PRESENCE_FRAMES = 60;
    static constexpr size_t RICH_PRESENCE_CHARS = 512;

    static void onSavedataUpdated(void* context);
    // Emulator thread, after a frame: mGBA's new samples into the ring at the skew the output callback asked for
    void resampleAudio();
    // Emulator thread, with the GL context current
    void pushFrame(int64_t presentDueTimeNs);
    // Hands the whole live save image to the save writer, only after the game wrote to it; emulator thread or while it is stopped
    void writeSave();
    // The 16 bytes of clock data mGBA appends to the save of a game with a real-time clock
    using ClockData = std::array<melonDS::u8, 16>;
    std::optional<ClockData> readClockData();
    // Makes the live save memory the state's bytes, keeping the file's clock data; what a state of 2.0.0 can lack of a small chip's save stays ([isWhole] is false)
    void restoreStateSave(const melonDS::u8* save, size_t length, bool isWhole, const std::optional<ClockData>& clock);
    // Puts the file's clock data back after a state's save memory of [length] bytes, where mGBA reads it
    void putClockData(const ClockData& clock, size_t length);
    void writeAudioRing(const melonDS::s16* frames, int count);
    // Emulator thread, before a frame: rebuilds the cheats from the latest list setCheats() left
    void applyPendingCheats();
    // Takes every cheat off: ROM patches undone, hook breakpoints cleared, sets freed
    void removeCheats();
    // Emulator thread, after a frame: the save pointer fetched again, then the achievements and every RICH_PRESENCE_FRAMES the rich presence
    void updateAchievements();
    // Drops the text formatted so far; a refresh already past its format can still store the old text once more; any thread
    void clearRichPresence();
    // Writes the RetroAchievements progress after the save memory, or none when it is too big or fails; returns the file length
    size_t writeAchievementsProgress(melonDS::u8* buffer, size_t size, size_t coreLength, size_t saveLength);
    // Emulator thread, after a frame
    void captureRewindState();
    // A state file load, without telling the scripts; false leaves the game as it was
    bool loadStateFile(const melonDS::u8* data, size_t size);
    void writeScreenshot();
    // copyScreen() with the drawings when luaDrawingsInScreenshots is on
    void copyScreenshot(melonDS::u32* pixels);

    struct mCore* core = nullptr;
    // The in-memory save mGBA writes to, owned by the core once loaded; the save writer puts it in the .sav
    struct VFile* saveFile = nullptr;
    std::unique_ptr<SaveManager> saveWriter;
    // Set by onSavedataUpdated() during runFrame() after the game wrote to save memory; emulator thread only
    bool isSaveUpdated = false;
    // The game wrote to save memory and mGBA waits for more before it tells us; the emulator thread writes, areSavesPending() reads
    std::atomic_bool isSaveSettling = false;
    // The frames in a row after which mGBA still waited, and the time of the first; emulator thread only
    melonDS::u32 dirtySaveFrames = 0;
    std::chrono::steady_clock::time_point saveDirtySince;

    std::vector<melonDS::u32> videoBuffer;
    // The game's own 240x160 in the presenter's BGRA order, for the screenshots too; mGBA keeps unchanged rows in videoBuffer, so that one stays untouched
    std::vector<melonDS::u32> uploadBuffer;
    FrameQueue frameQueue;
    // Its request and scene from any thread; the rest on the emulator thread, or any thread while it is parked
    GbaWideView wideView;
    // Set by loadRom() before the core is shared, then read only; it has its own lock
    std::shared_ptr<BattleNetworkCompanion> companion;

    // Pressed GBA keys, bit 0 A to bit 9 L as on the DS; any thread writes, the emulator thread applies them before a frame
    std::atomic<melonDS::u32> pressedKeys = 0;

    // A state file's size with the largest save and the largest RetroAchievements progress; set by loadRom()
    size_t maxStateSize = 0;
    // A state's mGBA section copied to an 8-byte boundary before mGBA reads it; sized by loadRom()
    std::vector<melonDS::u64> alignedState;
    // Made by loadRom(), which knows the state size; emulator thread, or any thread while it is parked, but RequestSettings() from any thread
    std::unique_ptr<melonDS::RewindManager> rewindManager;
    // Frames run since the start, the rewind window's clock; emulator thread, read while it is parked
    int frame = 0;
    // The settings the rewind manager starts with; set by the constructor, read by loadRom()
    melonDS::RewindManager::Settings initialRewindSettings;
    // Made by mGBA on the first list with cheats and freed by unloadROM(); emulator thread only
    struct mCheatDevice* cheatDevice = nullptr;
    // Set by loadRom() before the core is shared, then read only
    melonDS::u32 romCrc32 = 0;
    // The latest list from setCheats() for the emulator thread's next frame, under pendingCheatsLock
    std::mutex pendingCheatsLock;
    std::vector<std::string> pendingCheats;
    std::atomic_bool hasPendingCheats = false;

    // The app's screenshot buffer, which the emulator thread fills when takeScreenshot() asks
    melonDS::u32* screenshotBuffer;
    std::mutex screenshotLock;
    std::condition_variable screenshotDone;
    // Set by takeScreenshot() and cleared by the emulator thread once the screenshot is in the buffer, both under screenshotLock
    std::atomic_bool isScreenshotRequested = false;
    // Set by stop() under screenshotLock, so no wait outlives the emulator thread
    bool isStopped = false;
    // EmulatorConfiguration::luaDrawingsInScreenshots; any thread writes, the emulator thread reads
    std::atomic_bool luaDrawingsInScreenshots = false;

    GbaAudioResampler resampler;
    std::vector<melonDS::s16> resampledAudio;
    std::vector<melonDS::s16> audioChunk;
    // Written by the output callback, read by the emulator thread before each resample
    std::atomic<double> requestedSkew = 1.0;
    // IWRAM and EWRAM set by loadRom(); the save pointer fetched again before each use, as mGBA re-maps it; emulator thread only
    GbaMemoryView memoryView;
    // Its peek reads memoryView; FrameUpdate() and the rich presence run on the emulator thread, the other calls from any thread
    RetroAchievements::RetroAchievementsManager retroAchievementsManager;
    // Set once a progress that could not go in a state was logged; emulator thread, or any thread while it is parked
    bool isProgressFailureLogged = false;
    // The emulator thread writes the latest rich presence text, getRichPresenceStatus() copies it, both under richPresenceLock
    std::mutex richPresenceLock;
    std::array<char, RICH_PRESENCE_CHARS> richPresence {};

    // The 48 kHz output ring; the emulator thread writes, the output callback reads, both under audioLock
    std::mutex audioLock;
    std::array<melonDS::s16, AUDIO_RING_FRAMES * 2> audioRing {};
    int audioReadFrame = 0;
    int audioWriteFrame = 0;

    // Set by the constructor, then read only
    std::shared_ptr<MelonEventMessenger> eventMessenger;
    // Emulator thread, apart from the engine's own any-thread calls; the destructor stops it while mGBA still runs
    LuaEngine luaEngine;
};

}

#endif //GBACORE_H
