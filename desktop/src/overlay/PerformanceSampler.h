// Reads the performance overlay's values once a second on a thread of its own, as a sensor can take milliseconds; the thread starts with the first run.
#pragma once

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "FrameIntervals.h"
#include "OverlayText.h"
#include "SystemSources.h"

namespace Frontend
{

class EmulatorThread;

class PerformanceSampler
{
public:
    struct Sample
    {
        std::vector<OverlayItem> Items;
        // the graph's, oldest first; none without the graph
        std::optional<std::vector<float>> FrameTimesMs;
        bool IsEmpty() const { return Items.empty() && !FrameTimesMs; }
    };

    explicit PerformanceSampler(EmulatorThread& game) : Game(game) {}
    ~PerformanceSampler();

    // UI thread: a new run with [config], or none. Neither waits, and an earlier run's sample is dropped.
    void Start(const OverlayConfig& config) { Want(config); }
    void Stop() { Want(std::nullopt); }
    // UI thread: the sample made since the last call, if there's one
    std::optional<Sample> Take();

private:
    void Want(std::optional<OverlayConfig> config);
    void Run();
    // the sampler's thread from here on
    void Begin(const OverlayConfig& config);
    Sample Read(const OverlayConfig& config);
    std::optional<int> ReadCpuPercent();
    static bool NeedsIntervals(const OverlayConfig& config);

    EmulatorThread& Game;
    std::thread Thread;
    std::mutex Lock;
    std::condition_variable Wake;
    // under Lock: the run asked for, its number, and what it read last
    std::optional<OverlayConfig> Wanted;
    unsigned WantedRun = 0;
    std::optional<Sample> Latest;
    bool IsQuitting = false;

    SystemSources Sources;
    FrameIntervals Intervals {10, 1024};
    std::optional<double> LastCpuSeconds;
    int64_t LastCpuNs = 0;
};

}
