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
// what of a state is in memory: a DS game's about 7 MB with their room to grow, a DSi game's the whole buffer, both with the picture
constexpr uint64_t MB = 1024 * 1024;
constexpr uint64_t DS_STATE_BYTES = 9 * MB, EXPANSION_BYTES = 8 * MB, WHOLE_STATE_BYTES = 21 * MB;
// a GBA game's: 0.7 MB with the picture, and the room for the largest save and achievement progress in the whole buffer
constexpr uint64_t GBA_STATE_BYTES = 1 * MB, WHOLE_GBA_STATE_BYTES = 5 * MB;
constexpr uint64_t UNKNOWN_MEMORY_BYTES = 4096 * MB;

uint64_t StateBytes(const RewindGame& game, const RewindMemory& memory)
{
    if (game.IsGba)
        return memory.CountsWholeBuffers ? WHOLE_GBA_STATE_BYTES : GBA_STATE_BYTES;
    return game.IsDsi || memory.CountsWholeBuffers ? WHOLE_STATE_BYTES : DS_STATE_BYTES + (game.HasMemoryExpansion ? EXPANSION_BYTES : 0);
}

std::string SizeText(uint64_t bytes)
{
    char text[32];
    if (bytes >= 1024 * MB)
        snprintf(text, sizeof(text), "%.2f GB", bytes / (1024. * MB));
    else
        snprintf(text, sizeof(text), "%d MB", (int)(bytes / MB));
    return text;
}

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

int RewindStateCount(const RewindSettings& settings, const RewindGame& game, const RewindMemory& memory)
{
    uint64_t computer = memory.ComputerBytes ? memory.ComputerBytes : UNKNOWN_MEMORY_BYTES;
    uint64_t most = computer / 4 / StateBytes(game, memory), wanted = (uint64_t)(settings.LengthSeconds / std::max(settings.PeriodSeconds, 1));
    return (int)std::max<uint64_t>(std::min(wanted, most), 1);
}

std::string RewindMemoryText(const RewindSettings& settings, const RewindMemory& memory)
{
    // the settings know no game: the few DS games with the Memory expansion take more a state, and go back less where the memory limits it
    constexpr RewindGame DS, DSI {true, false};
    int ds = RewindStateCount(settings, DS, memory), dsi = RewindStateCount(settings, DSI, memory);
    uint64_t dsBytes = ds * StateBytes(DS, memory);
    std::string text = "Max. memory usage: " + SizeText(dsBytes) + " in most DS games, " + SizeText(dsi * StateBytes(DSI, memory)) + " in DSi games";
    if (memory.ComputerBytes > 0 && dsBytes > memory.ComputerBytes / 5)
        text += "\nMemory usage above recommended limit";
    int wanted = settings.LengthSeconds / std::max(settings.PeriodSeconds, 1);
    if (wanted < 1)
        text += "\nThe length is shorter than the save period, so the last state is kept, up to " + std::to_string(settings.PeriodSeconds) + "s back";
    else if (ds < wanted || dsi < wanted)
        text += "\nStates get at most a quarter of this computer's memory: DS games go back up to " + std::to_string(ds * settings.PeriodSeconds)
            + "s, DSi games up to " + std::to_string(dsi * settings.PeriodSeconds) + "s";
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
