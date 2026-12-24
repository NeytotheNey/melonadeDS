// Reads the performance overlay's values once a second on a thread of its own, as a sensor can take milliseconds; the thread starts with the first run.
#pragma once

#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "OverlayText.h"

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

    explicit PerformanceSampler(EmulatorThread& game);
    // Waits for the thread for a moment only: one stuck in a sensor is left behind with what it uses, and no longer reaches the game.
    ~PerformanceSampler();

    // UI thread: a new run with [config], or none. Neither waits, and an earlier run's sample is dropped.
    void Start(const OverlayConfig& config) { Want(config); }
    void Stop() { Want(std::nullopt); }
    // UI thread: the sample made since the last call, if there's one
    std::optional<Sample> Take();

private:
    // all the thread uses, which it owns too
    struct Worker;
    void Want(std::optional<OverlayConfig> config);

    std::shared_ptr<Worker> Work;
    std::thread Thread;
};

}
