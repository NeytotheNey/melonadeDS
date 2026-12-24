#include "FrameIntervals.h"

#include <algorithm>
#include <numeric>

namespace Frontend
{

std::optional<double> OnePercentLowFps(std::vector<int64_t>& intervalsNs)
{
    if (intervalsNs.empty())
        return std::nullopt;
    std::sort(intervalsNs.begin(), intervalsNs.end());
    size_t slowest = std::max<size_t>(1, intervalsNs.size() / 100);
    double meanNs = std::accumulate(intervalsNs.end() - (ptrdiff_t)slowest, intervalsNs.end(), 0.) / (double)slowest;
    return meanNs > 0 ? std::optional(1e9 / meanNs) : std::nullopt;
}

FrameIntervals::FrameIntervals(int seconds, int framesPerSecond)
    : Seconds((size_t)seconds, std::vector<int64_t>((size_t)framesPerSecond)), Counts((size_t)seconds)
{
}

void FrameIntervals::AddSecond(const std::function<size_t(int64_t* into, size_t room)>& drain)
{
    std::vector<int64_t>& second = Seconds[Next];
    Counts[Next] = std::min(drain(second.data(), second.size()), second.size());
    Next = (Next + 1) % Seconds.size();
}

void FrameIntervals::Clear()
{
    std::fill(Counts.begin(), Counts.end(), 0);
    Next = 0;
}

std::optional<double> FrameIntervals::OnePercentLow()
{
    Sorted.clear();
    for (size_t i = 0; i < Seconds.size(); i++)
        Sorted.insert(Sorted.end(), Seconds[i].begin(), Seconds[i].begin() + (ptrdiff_t)Counts[i]);
    return OnePercentLowFps(Sorted);
}

std::vector<float> FrameIntervals::NewestMs(size_t count) const
{
    std::vector<float> newest;
    for (size_t age = 1; age <= Seconds.size() && newest.size() < count; age++)
    {
        size_t second = (Next + Seconds.size() - age) % Seconds.size();
        for (size_t i = Counts[second]; i > 0 && newest.size() < count; i--)
            newest.push_back((float)(Seconds[second][i - 1] / 1e6));
    }
    std::reverse(newest.begin(), newest.end());
    return newest;
}

}
