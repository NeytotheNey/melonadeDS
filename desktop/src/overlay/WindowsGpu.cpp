#include "WindowsGpu.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

#include "SysfsText.h"

namespace Frontend
{

namespace
{

// what the overlay needs of d3dkmthk.h, which MinGW doesn't have
struct AdapterFromLuid { LUID Luid; UINT Adapter; };
struct AdapterToClose { UINT Adapter; };
struct AdapterQuery { UINT Adapter; UINT Type; void* Data; UINT Size; };
constexpr UINT NODE_PERFORMANCE = 61, ADAPTER_PERFORMANCE = 62;
struct NodePerformance
{
    UINT32 Node, Part;
    ULONGLONG Hertz, MaxHertz, MaxOverclockedHertz;
    ULONG Voltage, MaxVoltage, MaxOverclockedVoltage;
    ULONGLONG MaxTransitionLatency;
};
struct AdapterPerformance
{
    UINT32 Part;
    ULONGLONG MemoryHertz, MaxMemoryHertz, MaxOverclockedMemoryHertz, MemoryBandwidth, PcieBandwidth;
    ULONG FanRpm, PowerTenthsPercent, TemperatureTenths;
    UCHAR PowerStateOverride;
};

struct GraphicsKernel
{
    LONG (APIENTRY* Open)(AdapterFromLuid*) = nullptr;
    LONG (APIENTRY* Close)(const AdapterToClose*) = nullptr;
    LONG (APIENTRY* Query)(AdapterQuery*) = nullptr;
    bool IsThere() const { return Open && Close && Query; }
};

const GraphicsKernel& Kernel()
{
    static const GraphicsKernel kernel = []
    {
        GraphicsKernel found;
        if (HMODULE gdi = LoadLibraryExA("gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        {
            found.Open = (decltype(found.Open))(void*)GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid");
            found.Close = (decltype(found.Close))(void*)GetProcAddress(gdi, "D3DKMTCloseAdapter");
            found.Query = (decltype(found.Query))(void*)GetProcAddress(gdi, "D3DKMTQueryAdapterInfo");
        }
        return found;
    }();
    return kernel;
}

template <typename Data>
bool Ask(uint32_t adapter, UINT type, Data& data)
{
    AdapterQuery query {adapter, type, &data, sizeof(data)};
    return adapter && Kernel().Query(&query) == 0;
}

// what each engine has worked so far
std::vector<GpuEngineUse> TotalUses(const WindowsCounter& counter)
{
    std::vector<GpuEngineUse> uses;
    DWORD size = 0, count = 0;
    if (PdhGetRawCounterArrayA(counter.Get(), &size, &count, nullptr) != (PDH_STATUS)PDH_MORE_DATA)
        return uses;
    std::vector<uint64_t> buffer(size / sizeof(uint64_t) + 1);
    auto* items = (PDH_RAW_COUNTER_ITEM_A*)buffer.data();
    if (PdhGetRawCounterArrayA(counter.Get(), &size, &count, items) != ERROR_SUCCESS)
        return uses;
    for (DWORD i = 0; i < count; i++)
    {
        if (std::optional<GpuEngine> engine = ParseGpuEngine(items[i].szName))
            uses.push_back({*engine, (double)items[i].RawValue.FirstValue});
    }
    return uses;
}

// each engine's share between the last two collections, none before there are two
std::optional<std::vector<GpuEngineUse>> PercentUses(const WindowsCounter& counter)
{
    DWORD size = 0, count = 0;
    if (PdhGetFormattedCounterArrayA(counter.Get(), PDH_FMT_DOUBLE, &size, &count, nullptr) != (PDH_STATUS)PDH_MORE_DATA)
        return std::nullopt;
    std::vector<uint64_t> buffer(size / sizeof(uint64_t) + 1);
    auto* items = (PDH_FMT_COUNTERVALUE_ITEM_A*)buffer.data();
    if (PdhGetFormattedCounterArrayA(counter.Get(), PDH_FMT_DOUBLE, &size, &count, items) != ERROR_SUCCESS)
        return std::nullopt;
    std::vector<GpuEngineUse> uses;
    for (DWORD i = 0; i < count; i++)
    {
        // a process that has just started has no share yet
        bool isValid = items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA;
        std::optional<GpuEngine> engine = isValid ? ParseGpuEngine(items[i].szName) : std::nullopt;
        if (engine)
            uses.push_back({*engine, items[i].FmtValue.doubleValue});
    }
    return uses;
}

}

bool WindowsCounter::Open(const char* path)
{
    Close();
    if (PdhOpenQueryA(nullptr, 0, &Query) != ERROR_SUCCESS)
    {
        Query = nullptr;
        return false;
    }
    if (PdhAddEnglishCounterA(Query, path, 0, &Counter) == ERROR_SUCCESS)
        return true;
    Counter = nullptr;
    Close();
    return false;
}

void WindowsCounter::Close()
{
    if (Query)
        PdhCloseQuery(Query);
    Query = Counter = nullptr;
}

bool WindowsCounter::Collect() const
{
    return Query && PdhCollectQueryData(Query) == ERROR_SUCCESS;
}

void WindowsGpu::Probe()
{
    CloseAdapter();
    Memory.Close();
    Engine.reset();
    if (!Engines.IsOpen() && !Engines.Open("\\GPU Engine(*)\\Utilization Percentage"))
        return;
    if (Engines.Collect())
        Engine = MostUsedEngine(TotalUses(Engines), GetCurrentProcessId());
    if (!Engine)
        return;
    char path[128];
    snprintf(path, sizeof(path), "\\GPU Adapter Memory(luid_0x%08X_0x%08X_phys_%u)\\Dedicated Usage", Engine->LuidHigh, Engine->LuidLow, Engine->Part);
    (void)Memory.Open(path); // without it the memory isn't shown
    OpenAdapter();
}

void WindowsGpu::OpenAdapter()
{
    AdapterFromLuid open {{Engine->LuidLow, (LONG)Engine->LuidHigh}, 0};
    if (Kernel().IsThere() && Kernel().Open(&open) == 0)
        Adapter = open.Adapter;
}

void WindowsGpu::CloseAdapter()
{
    AdapterToClose close {Adapter};
    if (Adapter)
        (void)Kernel().Close(&close); // nothing to do about one that doesn't close
    Adapter = 0;
}

std::optional<int> WindowsGpu::Percent() const
{
    if (!Engine || !Engines.Collect())
        return std::nullopt;
    std::optional<std::vector<GpuEngineUse>> uses = PercentUses(Engines);
    return uses ? std::optional(BusiestEnginePercent(*uses, *Engine)) : std::nullopt;
}

std::optional<int64_t> WindowsGpu::MemoryKb() const
{
    PDH_FMT_COUNTERVALUE bytes {};
    if (!Memory.Collect() || PdhGetFormattedCounterValue(Memory.Get(), PDH_FMT_LARGE, nullptr, &bytes) != ERROR_SUCCESS)
        return std::nullopt;
    return bytes.largeValue / 1024;
}

std::optional<int> WindowsGpu::ClockMhz() const
{
    if (!Engine)
        return std::nullopt;
    NodePerformance performance {};
    performance.Node = Engine->Number;
    performance.Part = Engine->Part;
    // 0 where the driver doesn't say
    if (!Ask(Adapter, NODE_PERFORMANCE, performance) || performance.Hertz == 0)
        return std::nullopt;
    return (int)(performance.Hertz / 1000000);
}

std::optional<int> WindowsGpu::Celsius() const
{
    if (!Engine)
        return std::nullopt;
    AdapterPerformance performance {};
    performance.Part = Engine->Part;
    std::optional<double> celsius = Ask(Adapter, ADAPTER_PERFORMANCE, performance) ? BatteryCelsius(performance.TemperatureTenths) : std::nullopt;
    return celsius ? std::optional((int)std::lround(*celsius)) : std::nullopt;
}

}
