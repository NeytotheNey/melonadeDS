// The frame intervals of the last seconds, for the performance overlay's 1% low and frame time graph; one thread's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace Frontend
{

// 1e9 / the mean of the slowest 1% (at least one) of [intervalsNs], none without any; sorts them
std::optional<double> OnePercentLowFps(std::vector<int64_t>& intervalsNs);

class FrameIntervals
{
public:
    // keeps [seconds] of at most [framesPerSecond]
    FrameIntervals(int seconds, int framesPerSecond);

    // the oldest second makes room for what [drain] writes into the array it's given, whose count it returns
    void AddSecond(const std::function<size_t(int64_t* into, size_t room)>& drain);
    void Clear();
    std::optional<double> OnePercentLow();
    // the newest ones in milliseconds, oldest first, at most [count]
    std::vector<float> NewestMs(size_t count) const;

private:
    std::vector<std::vector<int64_t>> Seconds;
    std::vector<size_t> Counts;
    size_t Next = 0;
    std::vector<int64_t> Sorted;
};

}
