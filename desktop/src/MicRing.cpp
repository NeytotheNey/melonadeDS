#include "MicRing.h"

#include <algorithm>
#include <cmath>

namespace Frontend
{

void MicRing::Write(const int16_t* samples, int count)
{
    constexpr double STEP = INPUT_RATE / OUTPUT_RATE;
    if (count <= 0)
        return;
    uint64_t written = WriteCount.load(std::memory_order_relaxed);
    uint64_t end = ReadCount.load(std::memory_order_acquire) + CAPACITY;
    // place 0 is the last sample of the write before, place i the sample i - 1 of this one
    for (; Place < count; Place += STEP)
    {
        int index = (int)Place;
        double from = index == 0 ? Last : samples[index - 1], to = samples[index];
        if (written < end)
            Samples[written++ % CAPACITY].store((int16_t)std::lround(from + (to - from) * (Place - index)), std::memory_order_relaxed);
    }
    Place -= count;
    Last = samples[count - 1];
    WriteCount.store(written, std::memory_order_release);
}

int MicRing::Read(int16_t* out, int count)
{
    uint64_t written = WriteCount.load(std::memory_order_acquire), read = ReadCount.load(std::memory_order_relaxed);
    // the emulator fell behind: go on with the newest sound
    if (written - read > (uint64_t)count + MAX_BACKLOG)
        read = written - count;
    int taken = (int)std::min<uint64_t>(written - read, count);
    for (int i = 0; i < taken; i++)
        out[i] = Samples[(read + i) % CAPACITY].load(std::memory_order_relaxed);
    ReadCount.store(read + taken, std::memory_order_release);
    return taken;
}

void MicRing::Clear()
{
    ReadCount.store(WriteCount.load(std::memory_order_acquire), std::memory_order_release);
}

}
