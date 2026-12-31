#include "GbaCompanion.h"

#include "BattleNetworkCompanion.h"

namespace MelonDSAndroid
{

using melonDS::s32;
using melonDS::u8;
using melonDS::u32;

namespace
{

struct Entry
{
    // As in CompanionGames.kt
    int id;
    // Null for a ROM that is none of its games
    std::unique_ptr<GbaCompanion> (*create)(u32 romCrc32, const u8* rom, size_t romSize);
};

}

static constexpr Entry GAMES[] = {
    { 1, BattleNetworkCompanion::create },
};

std::unique_ptr<GbaCompanion> GbaCompanion::create(u32 romCrc32, const u8* rom, size_t romSize)
{
    for (const Entry& game : GAMES)
    {
        if (auto companion = game.create(romCrc32, rom, romSize))
        {
            companion->id = game.id;
            return companion;
        }
    }
    return nullptr;
}

void GbaCompanion::update(const GbaVideoMemory& memory)
{
    if (!isAsked.load(std::memory_order_relaxed)) [[likely]]
        return;
    std::unique_lock guard(lock, std::try_to_lock);
    // A picture is being drawn, so a later frame does it
    if (!guard)
        return;

    isAsked.store(false, std::memory_order_relaxed);
    read(memory);
}

std::vector<s32> GbaCompanion::ask()
{
    isAsked.store(true, std::memory_order_relaxed);
    std::lock_guard guard(lock);
    return values;
}

}
