// The running game's rewind states for the menus; what takes the instance runs on the emulator thread between frames, as it owns the states.
#pragma once

#include <cstdint>

#include "RewindSettings.h"
#include "ui/Host.h"

struct Options;
namespace MelonDSAndroid { class MelonInstance; }

namespace Frontend
{

// the computer's memory in bytes, which rewind_window's default follows
uint64_t MemoryBytes();
// this computer's, for the count of states
RewindMemory ComputerRewindMemory();

// Copies of the pictures, oldest state first; without memory for all of them, the newest states' that fit.
Ui::RewindList ListRewindStates(MelonDSAndroid::MelonInstance& instance);
// Goes back to the state of [frame], as a savestate load; false when it's gone or didn't load, with the game as it was.
bool LoadRewindState(const Options& opts, MelonDSAndroid::MelonInstance& instance, int frame);

}
