// Savestate and save files on disk: loading a state into the running game, writing one, the empty save a new game needs.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "types.h"

struct Options;
namespace MelonDSAndroid { class MelonInstance; }

bool EnsureSaveFile(const std::string& path);
bool LoadStateBytes(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::vector<melonDS::u8>& data, const std::string& name);
bool LoadStateFile(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::string& path);
bool SaveStateToPath(MelonDSAndroid::MelonInstance& emu, const std::filesystem::path& path);
bool ReadPath(const std::filesystem::path& path, std::vector<melonDS::u8>& out);
