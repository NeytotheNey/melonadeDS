#include "GpuEngines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace Frontend
{

std::optional<GpuEngine> ParseGpuEngine(const char* instance)
{
    GpuEngine engine;
    int read = std::sscanf(instance, "pid_%9u_luid_0x%8x_0x%8x_phys_%9u_eng_%9u", &engine.ProcessId, &engine.LuidHigh, &engine.LuidLow, &engine.Part,
        &engine.Number);
    return read == 5 ? std::optional(engine) : std::nullopt;
}

std::optional<GpuEngine> MostUsedEngine(const std::vector<GpuEngineUse>& uses, uint32_t processId)
{
    const GpuEngineUse* most = nullptr;
    for (const GpuEngineUse& use : uses)
    {
        if (use.Engine.ProcessId == processId && use.Amount > (most ? most->Amount : 0))
            most = &use;
    }
    return most ? std::optional(most->Engine) : std::nullopt;
}

int BusiestEnginePercent(const std::vector<GpuEngineUse>& uses, const GpuEngine& card)
{
    std::map<uint32_t, double> loads;
    double busiest = 0;
    for (const GpuEngineUse& use : uses)
    {
        if (use.Engine.IsOnCardOf(card))
            busiest = std::max(busiest, loads[use.Engine.Number] += use.Amount);
    }
    return (int)std::lround(std::min(busiest, 100.));
}

}
