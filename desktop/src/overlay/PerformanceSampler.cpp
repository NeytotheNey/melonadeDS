#include "PerformanceSampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "MonotonicClock.h"

#include "EmulatorThread.h"

namespace Frontend
{

namespace
{

constexpr auto INTERVAL = std::chrono::seconds(1);

std::optional<int> Rounded(std::optional<double> value)
{
    return value ? std::optional((int)std::lround(*value)) : std::nullopt;
}

}

PerformanceSampler::~PerformanceSampler()
{
    if (!Thread.joinable())
        return;
    {
        std::lock_guard guard(Lock);
        IsQuitting = true;
    }
    Wake.notify_all();
    Thread.join();
}

void PerformanceSampler::Want(std::optional<OverlayConfig> config)
{
    {
        std::lock_guard guard(Lock);
        Wanted = config;
        WantedRun++;
        Latest.reset();
    }
    Wake.notify_all();
    if (config && !Thread.joinable())
        Thread = std::thread([this] { Run(); });
}

std::optional<PerformanceSampler::Sample> PerformanceSampler::Take()
{
    std::lock_guard guard(Lock);
    std::optional<Sample> sample = std::move(Latest);
    Latest.reset();
    return sample;
}

void PerformanceSampler::Run()
{
    std::unique_lock lock(Lock);
    unsigned run = 0;
    std::optional<OverlayConfig> config;
    auto next = std::chrono::steady_clock::now();
    while (!IsQuitting)
    {
        if (run != WantedRun)
        {
            run = WantedRun;
            config = Wanted;
            lock.unlock();
            Game.KeepFrameIntervals(config && NeedsIntervals(*config));
            if (config)
                Begin(*config);
            next = std::chrono::steady_clock::now() + INTERVAL;
            lock.lock();
            continue;
        }
        auto isChanged = [&] { return IsQuitting || run != WantedRun; };
        if (!config)
        {
            Wake.wait(lock, isChanged);
            continue;
        }
        if (Wake.wait_until(lock, next, isChanged))
            continue;
        next = std::max(next + INTERVAL, std::chrono::steady_clock::now());
        lock.unlock();
        Sample sample = Read(*config);
        lock.lock();
        if (run == WantedRun)
            Latest = std::move(sample);
    }
    lock.unlock();
    Game.KeepFrameIntervals(false);
}

bool PerformanceSampler::NeedsIntervals(const OverlayConfig& config)
{
    return config.Monitors.Has(PerformanceMonitor::OnePercentLow) || config.IsGraphShown();
}

void PerformanceSampler::Begin(const OverlayConfig& config)
{
    Sources.Probe();
    Intervals.Clear();
    LastCpuSeconds = SystemSources::CpuSeconds();
    LastCpuNs = monotonicNanos();
}

PerformanceSampler::Sample PerformanceSampler::Read(const OverlayConfig& config)
{
    using M = PerformanceMonitor;
    auto has = [&](M monitor) { return config.Monitors.Has(monitor); };
    int64_t startNs = monotonicNanos();
    if (NeedsIntervals(config))
        Intervals.AddSecond([this](int64_t* into, size_t room) { return Game.DrainFrameIntervals(into, room); });
    OverlayValues values;
    if (has(M::Fps))
        values.Fps = (int)std::lround(Game.GetFps());
    if (has(M::OnePercentLow))
        values.OnePercentLowFps = Rounded(Intervals.OnePercentLow());
    if (has(M::Cpu))
        values.CpuPercent = ReadCpuPercent();
    if (has(M::Gpu))
        values.GpuPercent = Sources.GpuPercent();
    if (has(M::Ram))
        values.RamKb = Sources.ResidentKb();
    if (has(M::GpuMemory))
        values.GpuMemoryKb = Sources.GpuMemoryKb();
    if (has(M::Temperature) && !config.IsFull)
        values.TemperatureC = Sources.Celsius();
    if (config.IsFull)
    {
        if (has(M::Cpu))
            values.CpuClockMhz = Sources.CpuClockMhz();
        if (has(M::Gpu))
            values.GpuClockMhz = Sources.GpuClockMhz();
        if (std::optional<SystemSources::Memory> memory = has(M::Ram) ? Sources.SystemMemory() : std::nullopt)
        {
            values.SystemUsedKb = memory->UsedKb;
            values.SystemTotalKb = memory->TotalKb;
        }
        if (has(M::Temperature))
        {
            values.CpuTemperatureC = Sources.CpuCelsius();
            values.GpuTemperatureC = Sources.GpuCelsius();
            values.BatteryTemperatureC = Sources.BatteryCelsius();
        }
    }
    Sample sample {MakeOverlayItems(values, config.IsFull, config.IsStacked), std::nullopt};
    if (config.IsGraphShown())
        sample.FrameTimesMs = Intervals.NewestMs(OVERLAY_GRAPH_FRAMES);
    static const bool isLogged = getenv("MELONADE_TEST_OVERLAY_LOG") != nullptr;
    if (isLogged)
    {
        std::string text;
        for (const OverlayItem& item : sample.Items)
        {
            for (const OverlayRun& part : item)
                text += part.Text;
            text += " | ";
        }
        printf("overlay: %s(read in %.2f ms)\n", text.c_str(), (monotonicNanos() - startNs) / 1e6);
    }
    return sample;
}

std::optional<int> PerformanceSampler::ReadCpuPercent()
{
    std::optional<double> seconds = SystemSources::CpuSeconds();
    int64_t nowNs = monotonicNanos();
    if (!seconds)
        return std::nullopt;
    std::optional<double> before = LastCpuSeconds;
    double elapsed = (nowNs - LastCpuNs) / 1e9;
    LastCpuSeconds = seconds;
    LastCpuNs = nowNs;
    if (!before || elapsed <= 0)
        return std::nullopt;
    // a share of all cores
    double share = (*seconds - *before) / (elapsed * std::max(1u, std::thread::hardware_concurrency()));
    return std::clamp((int)std::lround(share * 100), 0, 100);
}

}
