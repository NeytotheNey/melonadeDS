#include "PerformanceSampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "MonotonicClock.h"

#include "EmulatorThread.h"
#include "FrameIntervals.h"
#include "SystemSources.h"

namespace Frontend
{

namespace
{

constexpr auto INTERVAL = std::chrono::seconds(1);
// how long quitting waits for a reading, which takes a millisecond or so
constexpr auto QUIT_WAIT = std::chrono::milliseconds(250);

bool NeedsIntervals(const OverlayConfig& config)
{
    return config.Monitors.Has(PerformanceMonitor::OnePercentLow) || config.IsGraphShown();
}

std::optional<int> Rounded(std::optional<double> value)
{
    return value ? std::optional((int)std::lround(*value)) : std::nullopt;
}

}

struct PerformanceSampler::Worker
{
    explicit Worker(EmulatorThread& game) : Game(&game) {}

    void Run();
    void Begin();
    Sample Read(const OverlayConfig& config);
    std::optional<int> ReadCpuPercent();

    std::mutex Lock;
    std::condition_variable Wake, Ended;
    // under Lock: the run asked for, its number, and what it read last
    std::optional<OverlayConfig> Wanted;
    unsigned WantedRun = 0;
    std::optional<Sample> Latest;
    bool IsQuitting = false, HasEnded = false;

    // the game while the sampler is there, under GameLock, which is never held for a sensor
    std::mutex GameLock;
    EmulatorThread* Game;

    // the thread's own
    SystemSources Sources;
    FrameIntervals Intervals {10, 1024};
    std::optional<double> LastCpuSeconds;
    int64_t LastCpuNs = 0;
};

PerformanceSampler::PerformanceSampler(EmulatorThread& game) : Work(std::make_shared<Worker>(game)) {}

void PerformanceSampler::Quit()
{
    {
        std::lock_guard guard(Work->GameLock);
        if (Work->Game)
            Work->Game->KeepFrameIntervals(false);
        Work->Game = nullptr;
    }
    std::lock_guard guard(Work->Lock);
    Work->IsQuitting = true;
    Work->Wake.notify_all();
}

void PerformanceSampler::Leave()
{
    Quit();
    if (Thread.joinable())
        Thread.detach();
}

PerformanceSampler::~PerformanceSampler()
{
    Quit();
    if (!Thread.joinable())
        return;
    std::unique_lock lock(Work->Lock);
    bool hasEnded = Work->Ended.wait_for(lock, QUIT_WAIT, [this] { return Work->HasEnded; });
    lock.unlock();
    if (hasEnded)
    {
        Thread.join();
        return;
    }
    fprintf(stderr, "overlay: a sensor doesn't answer, its thread is left behind\n");
    Thread.detach();
}

void PerformanceSampler::Want(std::optional<OverlayConfig> config)
{
    {
        std::lock_guard guard(Work->Lock);
        Work->Wanted = config;
        Work->WantedRun++;
        Work->Latest.reset();
    }
    Work->Wake.notify_all();
    if (config && !Thread.joinable())
        Thread = std::thread([work = Work] { work->Run(); });
}

std::optional<PerformanceSampler::Sample> PerformanceSampler::Take()
{
    std::lock_guard guard(Work->Lock);
    std::optional<Sample> sample = std::move(Work->Latest);
    Work->Latest.reset();
    return sample;
}

void PerformanceSampler::Worker::Run()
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
            {
                std::lock_guard guard(GameLock);
                if (Game)
                    Game->KeepFrameIntervals(config && NeedsIntervals(*config));
            }
            if (config)
                Begin();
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
    HasEnded = true;
    Ended.notify_all();
}

void PerformanceSampler::Worker::Begin()
{
    Sources.Probe();
    Intervals.Clear();
    LastCpuSeconds = SystemSources::CpuSeconds();
    LastCpuNs = monotonicNanos();
}

PerformanceSampler::Sample PerformanceSampler::Worker::Read(const OverlayConfig& config)
{
    using M = PerformanceMonitor;
    auto has = [&](M monitor) { return config.Monitors.Has(monitor); };
    int64_t startNs = monotonicNanos();
    OverlayValues values;
    {
        std::lock_guard guard(GameLock);
        if (NeedsIntervals(config))
            Intervals.AddSecond([this](int64_t* into, size_t room) { return Game ? Game->DrainFrameIntervals(into, room) : 0; });
        // (0 until it's measured)
        float fps = Game && has(M::Fps) ? Game->GetFps() : 0;
        if (fps > 0)
            values.Fps = (int)std::lround(fps);
    }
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

std::optional<int> PerformanceSampler::Worker::ReadCpuPercent()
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
