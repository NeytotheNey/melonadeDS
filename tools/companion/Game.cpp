#include "Game.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <tuple>

#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/gba.h>
#include <mgba-util/vfs.h>

#include "Files.h"
#include "GbaStateFile.h"

using namespace MelonDSAndroid;
using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

static constexpr size_t MAX_ROM_SIZE = GBA_SIZE_ROM0;
// Where a ROM's header has a byte that is the same in all of them, which the GBA checks
static constexpr size_t HEADER_MARK = 0xB2;
static constexpr u8 HEADER_MARK_VALUE = 0x96;
static constexpr size_t HEADER_SIZE = 0xC0;
// As in GbaCore: the largest chip and a clock's data
static constexpr size_t MAX_SAVE_SIZE = GBA_SIZE_FLASH1M + 16;
// Far more than a state with a save and achievements
static constexpr size_t MAX_STATE_SIZE = 16 << 20;

struct CrashLogger : mLogger
{
    bool hasCrashed;
};

// Only that the game crashed, which mGBA repeats for each step after it
static void logMessage(struct mLogger* logger, int, enum mLogLevel level, const char* format, va_list args)
{
    bool& hasCrashed = static_cast<CrashLogger*>(logger)->hasCrashed;
    if (level != mLOG_FATAL || hasCrashed)
        return;
    hasCrashed = true;
    fputs("the game crashed: ", stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
}

static CrashLogger crashLogger = { { logMessage, nullptr }, false };

static std::vector<u8> readRom(const std::string& path)
{
    std::vector<u8> rom = readFile(path, MAX_ROM_SIZE);
    if (rom.size() < HEADER_SIZE || rom[HEADER_MARK] != HEADER_MARK_VALUE)
        throw std::runtime_error(path + " is not a GBA ROM");
    return rom;
}

Game::Game(const std::string& romPath, const std::string& savePath) : rom(readRom(romPath)), pixels(WIDTH * HEIGHT)
{
    const std::vector<u8> save = savePath.empty() ? std::vector<u8>() : readFile(savePath, MAX_SAVE_SIZE);

    static_assert(sizeof(mColor) == sizeof(u32));
    mLogSetDefaultLogger(&crashLogger);
    core = GBACoreCreate();
    if (!core || !core->init(core))
        throw std::runtime_error("mGBA did not start");
    // No settings are loaded, so it uses its built-in BIOS
    mCoreInitConfig(core, nullptr);
    // A game with a clock then does the same in each run
    core->rtc.override = RTC_FAKE_EPOCH;
    core->setVideoBuffer(core, reinterpret_cast<mColor*>(pixels.data()), WIDTH);
    if (!core->loadROM(core, VFileFromConstMemory(rom.data(), rom.size())))
        throw std::runtime_error("mGBA did not take the ROM " + romPath);
    core->checksum(core, &crc32, mCHECKSUM_CRC32);
    loadSave(save.data(), save.size());
    reset();
}

Game::~Game()
{
    core->unloadROM(core);
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
}

void Game::loadSave(const u8* data, size_t size)
{
    // A copy, so the game's saves never reach the file
    struct VFile* save = VFileMemChunk(size ? data : nullptr, size);
    if (!save || !core->loadSave(core, save))
        throw std::runtime_error("mGBA did not take the battery save");
}

void Game::loadState(const std::string& path)
{
    const std::vector<u8> file = readFile(path, MAX_STATE_SIZE);
    GbaStateFile::Sections sections;
    if (!GbaStateFile::read(file.data(), file.size(), sections))
        sections = { .core = file.data(), .coreLength = file.size() };
    if (sections.coreLength != core->stateSize(core) || sections.saveLength > MAX_SAVE_SIZE)
        throw std::runtime_error(path + " is neither a GBA state of the app nor a whole state of mGBA's core");

    if (sections.saveLength > 0)
    {
        loadSave(sections.save, sections.saveLength);
        reset();
    }
    // Aligned, which a section in the file doesn't have to be
    const std::vector<u8> state(sections.core, sections.core + sections.coreLength);
    if (!core->loadState(core, state.data()))
        throw std::runtime_error(path + " is a state of another game, or damaged");
}

std::vector<u8> Game::saveState() const
{
    void* clone = nullptr;
    const size_t saveSize = core->savedataClone(core, &clone);
    const std::unique_ptr<void, decltype(&free)> save(clone, free);
    std::vector<u8> state(core->stateSize(core));
    std::vector<u8> file(GbaStateFile::fileSize(state.size(), saveSize, 0));
    if (!core->saveState(core, state.data()) || !GbaStateFile::writeHeader(file.data(), file.size(), (u32) state.size(), (u32) saveSize, 0))
        throw std::runtime_error("mGBA did not save the state");
    std::copy(state.begin(), state.end(), file.begin() + GbaStateFile::HEADER_SIZE);
    if (saveSize > 0)
        std::memcpy(file.data() + GbaStateFile::HEADER_SIZE + state.size(), save.get(), saveSize);
    return file;
}

void Game::reset()
{
    core->reset(core);
}

void Game::run(u32 keys, int frames)
{
    core->setKeys(core, keys);
    for (int i = 0; i < frames && !hasCrashed(); i++)
        core->runFrame(core);
}

bool Game::hasCrashed() const
{
    return crashLogger.hasCrashed;
}

void Game::poke(u32 address, u32 value, int bytes)
{
    const struct GBA& gba = *static_cast<struct GBA*>(core->board);
    for (const auto& [start, size, memory] : { std::tuple(GBA_BASE_EWRAM, GBA_SIZE_EWRAM, gba.memory.wram), std::tuple(GBA_BASE_IWRAM, GBA_SIZE_IWRAM, gba.memory.iwram) })
    {
        const u32 offset = address - start;
        if (address < (u32) start || offset > (u32) size - bytes)
            continue;
        for (int i = 0; i < bytes; i++)
            reinterpret_cast<u8*>(memory)[offset + i] = (u8) (value >> (8 * i));
        return;
    }
    throw std::runtime_error("the address to poke is not in main RAM (0x02000000 to 0x0203FFFF) or internal RAM (0x03000000 to 0x03007FFF)");
}

std::vector<u8> Game::getMemory() const
{
    const struct GBA& gba = *static_cast<struct GBA*>(core->board);
    std::vector<u8> memory(GBA_SIZE_EWRAM + GBA_SIZE_IWRAM);
    std::memcpy(memory.data(), gba.memory.wram, GBA_SIZE_EWRAM);
    std::memcpy(memory.data() + GBA_SIZE_EWRAM, gba.memory.iwram, GBA_SIZE_IWRAM);
    return memory;
}

GbaVideoMemory Game::getVideoMemory() const
{
    const struct GBA& gba = *static_cast<struct GBA*>(core->board);
    return { gba.memory.io, gba.video.palette, gba.video.vram, gba.video.oam.raw, reinterpret_cast<const u8*>(gba.memory.wram) };
}
