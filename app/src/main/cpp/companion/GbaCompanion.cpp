#include "GbaCompanion.h"

#include "BattleNetworkCompanion.h"

namespace MelonDSAndroid
{

using melonDS::s32;
using melonDS::u8;
using melonDS::u32;

// Each gives null for a ROM that is none of its games
static constexpr std::unique_ptr<GbaCompanion> (*GAMES[])(u32 romCrc32, const u8* rom, size_t romSize) = {
    BattleNetworkCompanion::create,
};

std::unique_ptr<GbaCompanion> GbaCompanion::create(u32 romCrc32, const u8* rom, size_t romSize)
{
    for (const auto create : GAMES)
    {
        if (auto companion = create(romCrc32, rom, romSize))
            return companion;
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
