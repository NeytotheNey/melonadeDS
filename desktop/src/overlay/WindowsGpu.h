// What Windows tells of the graphics card this process draws with, without a driver or admin rights. One thread's at a time.
#pragma once

#include <cstdint>
#include <optional>

#include "GpuEngines.h"

namespace Frontend
{

// a performance counter of Windows, with every instance its path matches
class WindowsCounter
{
public:
    WindowsCounter() = default;
    ~WindowsCounter() { Close(); }
    WindowsCounter(const WindowsCounter&) = delete;
    WindowsCounter& operator=(const WindowsCounter&) = delete;

    // [path] in English, whatever Windows' language
    bool Open(const char* path);
    void Close();
    bool IsOpen() const { return Counter; }
    // a rate is between the last two
    bool Collect() const;
    void* Get() const { return Counter; }

private:
    void* Query = nullptr;
    void* Counter = nullptr;
};

class WindowsGpu
{
public:
    WindowsGpu() = default;
    ~WindowsGpu() { CloseAdapter(); }
    WindowsGpu(const WindowsGpu&) = delete;
    WindowsGpu& operator=(const WindowsGpu&) = delete;

    // Finds the card this process has used the most; the first one takes half a second, as Windows reads its list of counters.
    void Probe();
    bool HasCard() const { return Engine.has_value(); }
    // since the last call or the probe
    std::optional<int> Percent() const;
    // the dedicated memory in use
    std::optional<int64_t> MemoryKb() const;
    // the clock of the engine this process uses the most
    std::optional<int> ClockMhz() const;
    std::optional<int> Celsius() const;

private:
    void OpenAdapter();
    void CloseAdapter();

    WindowsCounter Engines, Memory;
    std::optional<GpuEngine> Engine;
    // the graphics kernel's handle, 0 without one
    uint32_t Adapter = 0;
};

}
