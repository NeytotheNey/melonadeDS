// The rewind settings (the app's enable_rewind, rewind_period and rewind_window) and the rewind window's plain parts; tested without the core.
#pragma once

#include <cstdint>
#include <string>

namespace Frontend
{

constexpr int REWIND_PERIOD_MAX_SECONDS = 60;
constexpr int REWIND_PERIOD_DEFAULT_SECONDS = 10;
// rewind_window counts in steps of ten seconds
constexpr int REWIND_STEP_SECONDS = 10;
constexpr int REWIND_STEPS_MAX = 90;

struct RewindSettings
{
    bool IsEnabled = false;
    int PeriodSeconds = REWIND_PERIOD_DEFAULT_SECONDS;
    int LengthSeconds = 0;
};
// the values as stored, cut to what the settings offer
RewindSettings MakeRewindSettings(bool isEnabled, int periodSeconds, int steps);

// The length's default by the computer's memory, as the app's defaultRewindWindowSteps
int DefaultRewindSteps(uint64_t memoryBytes);

// what the states are counted against: the computer's memory (0 unknown), and whether a state's whole buffer counts or what's written of it
struct RewindMemory
{
    uint64_t ComputerBytes = 0;
    bool CountsWholeBuffers = false;
};
// what of the running game a state's size depends on
struct RewindGame
{
    bool IsDsi = false;
    // the GBA slot's Memory expansion, whose memory is in every state
    bool HasMemoryExpansion = false;
    // a GBA game, not a DS game with something in its slot
    bool IsGba = false;
};
// The states kept: as many as the settings ask for in a quarter of the memory, and at least one, also when the length is under the period.
int RewindStateCount(const RewindSettings& settings, const RewindGame& game, const RewindMemory& memory);
// what the settings say about the memory the states take, and how far back they go where that isn't the chosen length
std::string RewindMemoryText(const RewindSettings& settings, const RewindMemory& memory);

// "43.56s" or "2m37.93s": how long before the game's frame [currentFrame] the frame [frame] was
std::string RewindTimeText(int currentFrame, int frame);

// The left of the rewind window's row of [count] items [itemWidth] wide in [room], centered when they fit, and how far it scrolls.
struct RewindRow
{
    float Left = 0, Most = 0;
};
RewindRow PlaceRewindRow(int count, float itemWidth, float room);
// the scroll that puts item [index] in the middle, as far as the row goes
float RewindScrollTo(int index, float itemWidth, float room, float most);

}
