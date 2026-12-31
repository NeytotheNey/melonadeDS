#ifndef GBACOMPANION_H
#define GBACOMPANION_H

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

struct GbaVideoMemory;

/** What a GBA game's companion screen shows, as numbers, pictures and texts whose meaning only the game's class here and its CompanionGame in Kotlin know. It only reads the game's memory. */
class GbaCompanion
{
public:
    /** The companion of the game with this CRC32, which copies what it needs of [rom], or null for a game without one. */
    static std::unique_ptr<GbaCompanion> create(melonDS::u32 romCrc32, const melonDS::u8* rom, size_t romSize);

    virtual ~GbaCompanion() = default;
    GbaCompanion(const GbaCompanion&) = delete;
    GbaCompanion& operator=(const GbaCompanion&) = delete;

    /** The game's ID in CompanionGames.kt, never 0. */
    int getId() const { return id; }
    /** Emulator thread, after a frame: reads the game's [memory] if ask() was called since the last time; never waits. */
    void update(const GbaVideoMemory& memory);
    /** The newest values, and the emulator thread reads the next ones; any thread but the emulator's. */
    std::vector<melonDS::s32> ask();
    /** Draws the picture [pictureId] of this [kind] as 0xAARRGGBB, which can take a while; false if there is none or [size] is not its number of pixels; any thread but the emulator's. */
    virtual bool drawPicture(int kind, int pictureId, melonDS::u32* pixels, size_t size) const = 0;
    /** The text [textId] of this [kind] in ASCII, or null if there is none; any thread but the emulator's. */
    virtual std::optional<std::string> getText(int kind, int textId) const = 0;

protected:
    GbaCompanion(int id, size_t valueCount) : values(valueCount), id(id) {}

    /** Emulator thread, with the lock held: updates the values without waiting; only after an ask(), so a small allocation is fine. */
    virtual void read(const GbaVideoMemory& memory) = 0;

    // Guards the values and all else that read() writes; the emulator thread only tries it, so a drawing never holds up a frame
    mutable std::mutex lock;
    std::vector<melonDS::s32> values;

private:
    const int id;
    // Set by the thread that asks, cleared by the emulator thread
    std::atomic_bool isAsked = false;
};

}

#endif //GBACOMPANION_H
