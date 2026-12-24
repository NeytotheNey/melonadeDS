// Reads the instances of Windows' "GPU Engine" counters for the performance overlay; plain logic, tested alone.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace Frontend
{

// one engine of a graphics card (3D, copy, video decode), as one process uses it
struct GpuEngine
{
    uint32_t ProcessId = 0;
    // the card's LUID, and which of several linked cards it is
    uint32_t LuidHigh = 0, LuidLow = 0, Part = 0;
    uint32_t Number = 0;
    bool IsOnCardOf(const GpuEngine& other) const { return LuidHigh == other.LuidHigh && LuidLow == other.LuidLow && Part == other.Part; }
};

// [Amount] is the time worked so far or a share in percent
struct GpuEngineUse
{
    GpuEngine Engine;
    double Amount = 0;
};

// "pid_1234_luid_0x00000000_0x00015EA5_phys_0_eng_3_engtype_Copy"
std::optional<GpuEngine> ParseGpuEngine(const char* instance);
// the engine [processId] has used the most, none when it has used none
std::optional<GpuEngine> MostUsedEngine(const std::vector<GpuEngineUse>& uses, uint32_t processId);
// the load of the busiest engine of [card]'s card, by every process
int BusiestEnginePercent(const std::vector<GpuEngineUse>& uses, const GpuEngine& card);

}
