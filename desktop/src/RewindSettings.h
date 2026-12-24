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
// what the settings say about the memory the states take, with a warning over a fifth of the computer's
std::string RewindMemoryText(int periodSeconds, int steps, uint64_t memoryBytes);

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
