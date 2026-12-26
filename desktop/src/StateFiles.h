// Savestate files on disk: loading a state into the running game and writing one, on the emulator thread between frames.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "types.h"

struct Options;
namespace MelonDSAndroid { class EmulatorCore; class MelonInstance; }

bool LoadStateBytes(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::vector<melonDS::u8>& data, const std::string& name);
bool LoadStateFile(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::string& path);
bool SaveStateToPath(MelonDSAndroid::MelonInstance& emu, const std::filesystem::path& path);
// the same for a GBA game, whose states are GbaStateFile's; a state that is refused leaves the game as it was
bool LoadGbaStateFile(MelonDSAndroid::EmulatorCore& core, const std::string& path);
bool SaveGbaStateToPath(MelonDSAndroid::EmulatorCore& core, const std::filesystem::path& path);
