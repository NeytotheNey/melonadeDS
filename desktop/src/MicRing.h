// The microphone's samples between the recording thread and the emulator thread: one writer, one reader, no locks and no allocation.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace Frontend
{

class MicRing
{
public:
    // what Write takes
    static constexpr int INPUT_RATE = 48000;
    // the core reads a sample every 704 cycles at 60 frames a second, as in the app's MicInputOboeCallback
    static constexpr double OUTPUT_RATE = 47743.4659091;
    static constexpr int CAPACITY = 8192; // a power of two

    // recording thread: resampled to OUTPUT_RATE; what doesn't fit is dropped
    void Write(const int16_t* samples, int count);
    // emulator thread: at most [count] samples; returns how many
    int Read(int16_t* out, int count);
    // emulator thread: drops what's there
    void Clear();

private:
    // more than this left over after a read is old sound
    static constexpr int MAX_BACKLOG = 2048;

    std::array<std::atomic<int16_t>, CAPACITY> Samples {};
    std::atomic<uint64_t> WriteCount = 0, ReadCount = 0;
    // the writer's: the next sample's place after the last one of the write before, and that one
    double Place = 0;
    int16_t Last = 0;
};

}
