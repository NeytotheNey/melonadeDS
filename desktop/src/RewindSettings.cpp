#include "RewindSettings.h"

#include <algorithm>
#include <cstdio>

namespace Frontend
{

namespace
{

constexpr int FRAMES_PER_SECOND = 60;
// a computer sold with 6 GB reports a little less
constexpr uint64_t LOW_MEMORY_LIMIT_BYTES = 6'500'000'000ull;
constexpr int LOW_MEMORY_STEPS = 7, DEFAULT_STEPS = 15;
constexpr int DS_STATE_MB = 8;

// "10", "2.5" or "37.93"
std::string SecondsText(int hundredths)
{
    char text[32];
    if (hundredths % 100 == 0)
        snprintf(text, sizeof(text), "%d", hundredths / 100);
    else if (hundredths % 10 == 0)
        snprintf(text, sizeof(text), "%d.%d", hundredths / 100, hundredths % 100 / 10);
    else
        snprintf(text, sizeof(text), "%d.%02d", hundredths / 100, hundredths % 100);
    return text;
}

}

RewindSettings MakeRewindSettings(bool isEnabled, int periodSeconds, int steps)
{
    return {isEnabled, std::clamp(periodSeconds, 1, REWIND_PERIOD_MAX_SECONDS), std::clamp(steps, 1, REWIND_STEPS_MAX) * REWIND_STEP_SECONDS};
}

int DefaultRewindSteps(uint64_t memoryBytes)
{
    return memoryBytes < LOW_MEMORY_LIMIT_BYTES ? LOW_MEMORY_STEPS : DEFAULT_STEPS;
}

std::string RewindMemoryText(int periodSeconds, int steps, uint64_t memoryBytes)
{
    uint64_t megabytes = (uint64_t)(steps * REWIND_STEP_SECONDS / std::max(periodSeconds, 1)) * DS_STATE_MB;
    char size[32];
    if (megabytes >= 1024)
        snprintf(size, sizeof(size), "%.2f GB", megabytes / 1024.);
    else
        snprintf(size, sizeof(size), "%d MB", (int)megabytes);
    std::string text = std::string("Max. memory usage in DS games: ") + size + " (DSi games use about 2.5 times more)";
    if (memoryBytes > 0 && megabytes * 1024 * 1024 > memoryBytes / 5)
        text += "\nMemory usage above recommended limit";
    return text;
}

std::string RewindTimeText(int currentFrame, int frame)
{
    int hundredths = (int)((int64_t)std::max(currentFrame - frame, 0) * 100 / FRAMES_PER_SECOND);
    int minutes = hundredths / 6000;
    return minutes > 0 ? std::to_string(minutes) + "m" + SecondsText(hundredths % 6000) + "s" : SecondsText(hundredths) + "s";
}

RewindRow PlaceRewindRow(int count, float itemWidth, float room)
{
    float total = count * itemWidth;
    return {std::max((room - total) / 2, 0.f), std::max(total - room, 0.f)};
}

float RewindScrollTo(int index, float itemWidth, float room, float most)
{
    return std::clamp((index + 0.5f) * itemWidth - room / 2, 0.f, most);
}

}
