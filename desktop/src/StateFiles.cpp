#include "StateFiles.h"

#include <cstdio>

#include "EmulatorCore.h"
#include "MelonInstance.h"
#include "Savestate.h"

#include "CommandLine.h"
#include "FileUtil.h"
#include "RunConfig.h"
#include "RunOptions.h"
#include "Settings.h"

using namespace melonDS;
namespace fs = std::filesystem;

using Frontend::ReadFile;

namespace
{

// Writes through a temp file, so a failed write keeps the old state.
bool WriteState(const fs::path& path, const void* data, size_t size)
{
    std::error_code error;
    fs::path target = Frontend::WriteTarget(path, error);
    if (error || !Frontend::WriteFileAtomically(target, data, size))
    {
        fprintf(stderr, "can't write savestate %s\n", Frontend::PathToUtf8(path).c_str());
        return false;
    }
    printf("saved state: %s (%zu bytes)\n", Frontend::PathToUtf8(path).c_str(), size);
    return true;
}

}

bool LoadStateBytes(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::vector<u8>& data, const std::string& name)
{
    // A failed load restores the backup; the .sav on disk stays until the game saves again.
    Savestate state(const_cast<u8*>(data.data()), (u32)data.size(), false);
    bool loaded = emu.loadState(&state);
    if (!loaded)
    {
        // Retry a state with no RA section as a core-only state, but only then, since a second try would undo the restore.
        Savestate raw(const_cast<u8*>(data.data()), (u32)data.size(), false);
        if (!raw.Error && !raw.HasSection("RCHV"))
        {
            Savestate backup;
            bool backedUp = !backup.Error && emu.saveState(&backup) && !backup.Error;
            if (backedUp)
            {
                Savestate rawLoad(const_cast<u8*>(data.data()), (u32)data.size(), false);
                loaded = !rawLoad.Error && emu.getNds()->DoSavestate(&rawLoad) && !rawLoad.Error;
                if (loaded)
                    printf("state: %s has no RetroAchievements section, loaded the core's part\n", name.c_str());
                else
                {
                    Savestate back(backup.Buffer(), backup.Length(), false);
                    if (back.Error || !emu.loadState(&back))
                        fprintf(stderr, "savestate %s: the game couldn't be put back as it was\n", name.c_str());
                }
            }
        }
    }
    if (!loaded)
    {
        fprintf(stderr, "savestate %s didn't load\n", name.c_str());
        return false;
    }
    SetDateTime(opts, *emu.getNds());
    printf("state: %s\n", name.c_str());
    return true;
}

bool LoadStateFile(const Options& opts, MelonDSAndroid::MelonInstance& emu, const std::string& path)
{
    std::vector<u8> data;
    if (!ReadFile(path, data) || data.empty())
    {
        fprintf(stderr, "can't read savestate %s\n", path.c_str());
        return false;
    }
    return LoadStateBytes(opts, emu, data, path);
}

bool SaveStateToPath(MelonDSAndroid::MelonInstance& emu, const fs::path& path)
{
    Savestate state;
    if (state.Error || !emu.saveState(&state) || state.Error)
    {
        fprintf(stderr, "can't make a savestate\n");
        return false;
    }
    return WriteState(path, state.Buffer(), state.Length());
}

bool LoadGbaStateFile(MelonDSAndroid::EmulatorCore& core, const std::string& path)
{
    std::error_code error;
    uint64_t size = Frontend::FileSize(Frontend::PathFromUtf8(path), error);
    if (!error && size > core.getMaxStateFileSize())
    {
        fprintf(stderr, "savestate %s didn't load: it's bigger than any GBA state\n", path.c_str());
        return false;
    }
    std::vector<u8> data;
    if (error || !ReadFile(path, data) || data.empty())
    {
        fprintf(stderr, "can't read savestate %s\n", path.c_str());
        return false;
    }
    if (!core.deserializeState(data.data(), data.size()))
    {
        fprintf(stderr, "savestate %s didn't load: it's damaged or not a state of this GBA game\n", path.c_str());
        return false;
    }
    printf("state: %s\n", path.c_str());
    return true;
}

bool SaveGbaStateToPath(MelonDSAndroid::EmulatorCore& core, const fs::path& path)
{
    std::vector<u8> state(core.getMaxStateSize());
    size_t size = core.serializeState(state.data(), state.size());
    if (size == 0)
    {
        fprintf(stderr, "can't make a savestate\n");
        return false;
    }
    return WriteState(path, state.data(), size);
}
