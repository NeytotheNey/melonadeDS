// The running game's rewind states for the menus; what takes the core runs on the emulator thread between frames, as it owns the states.
#pragma once

#include <cstdint>

#include "RewindSettings.h"
#include "ui/Host.h"

struct Options;
namespace MelonDSAndroid { class EmulatorCore; class MelonInstance; }

namespace Frontend
{

// the computer's memory in bytes, which rewind_window's default follows
uint64_t MemoryBytes();
// this computer's, for the count of states
RewindMemory ComputerRewindMemory();

// Copies of the pictures, oldest state first; without memory for all of them, the newest states' that fit.
Ui::RewindList ListRewindStates(MelonDSAndroid::EmulatorCore& core);
// Goes back to the state of [frame], as a savestate load; false when it's gone or didn't load, with the game as it was. [ds] is [core] in a DS game, else null.
bool LoadRewindState(const Options& opts, MelonDSAndroid::EmulatorCore& core, MelonDSAndroid::MelonInstance* ds, int frame);

}
