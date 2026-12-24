// What the performance overlay reads of the process and the computer; a value the system doesn't give stays empty. One thread's at a time.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include "WindowsGpu.h"
#endif

namespace Frontend
{

class SystemSources
{
public:
    enum class TemperatureFrom { None, Cpu, Battery, Gpu };
    struct Memory { int64_t UsedKb = 0, TotalKb = 0; };

    // [root] is "/" but in tests
    explicit SystemSources(std::filesystem::path root = "/") : Root(std::move(root)) {}

    // Finds what to read, such as the files or counters of the graphics card this process draws with, so once it draws.
    void Probe();
    bool HasGpuLoad() const;
    bool HasGpuMemory() const;
    TemperatureFrom TemperatureSource() const;

    // this process's CPU time in seconds and its memory
    static std::optional<double> CpuSeconds();
    std::optional<int64_t> ResidentKb() const;
    std::optional<Memory> SystemMemory() const;
    // the fastest core's
    std::optional<int> CpuClockMhz() const;
    std::optional<int> GpuPercent() const;
    std::optional<int> GpuClockMhz() const;
    // the card's memory in use, by every program
    std::optional<int64_t> GpuMemoryKb() const;
    // the hottest CPU sensor
    std::optional<int> CpuCelsius() const;
    std::optional<int> GpuCelsius() const;
    std::optional<int> BatteryCelsius() const;
    // the CPU's, or the battery's where the CPU has none, or else the graphics card's
    std::optional<int> Celsius() const;

private:
    std::filesystem::path Root;
    std::vector<std::string> CpuClocks, CpuSensors;
    std::string BatterySensor;
#ifdef _WIN32
    WindowsGpu Gpu;
#else
    std::string GpuLoad, GpuMemory, GpuClock, GpuSensor;
#endif
};

}
