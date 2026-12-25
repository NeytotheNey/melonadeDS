// The app's save folder settings (use_rom_dir, sram_dir, save_state_location), the folders before it, and the rules about folders and names.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Frontend
{

class Settings;

// What the code about saves needs of files beyond FileUtil.
namespace SaveFiles
{

// from the root and without "." and ".."
std::filesystem::path WholePath(const std::filesystem::path& path);
bool IsFile(const std::filesystem::path& path);
bool IsSameFile(const std::filesystem::path& a, const std::filesystem::path& b);
std::optional<uint64_t> SizeOf(const std::filesystem::path& file);
// the write time in seconds since 1970, 0 without one
int64_t TimeOf(const std::filesystem::path& file);
// the whole file; nothing when it can't be read whole or is larger than any save
std::optional<std::string> Read(const std::filesystem::path& file);
// NotFlushed: it's there, but the disk didn't confirm it; the other two leave [file] as it was
enum class ReplaceResult { Done, NotFlushed, Refused, Failed };
// [data] on the disk under another name first, then in [file]'s place in one step, with its permissions; [isAllowed] is asked right before that step.
ReplaceResult Replace(const std::filesystem::path& file, const std::string& data, const std::function<bool()>& isAllowed);
// what [file] and its folder have is on the disk itself, as far as the file system can tell
bool IsOnDisk(const std::filesystem::path& file);
// [file] can be written to, and a file can be made beside it, as Replace does
bool IsReplaceable(const std::filesystem::path& file);
// true when it's gone, or wasn't there; a failure is logged
bool Remove(const std::filesystem::path& file);
// [to] gets [from]'s write time, as far as its drive can keep it
void CopyTime(const std::filesystem::path& from, const std::filesystem::path& to);
// the drive's root of a Windows path, or its network share ("\\server\share\")
std::string DriveOf(const std::string& windowsPath);

}

struct SaveFolder
{
    std::filesystem::path Path;
    // PlaceInFileSystem of the folder when it was picked, empty when that isn't known
    std::string Place;
};

struct SaveSettings
{
    enum class StateLocation { SaveFolder, RomFolder, Internal };

    bool IsBesideRom = true;
    // the save folder, also while it's switched off; empty without one
    SaveFolder Folder;
    // the save folders before it, newest first
    std::vector<SaveFolder> Earlier;
    StateLocation States = StateLocation::SaveFolder;

    static SaveSettings Read(const Settings& settings);
};

// the settings key of the picked folder and its place in its file system, a list of the two
constexpr const char* SAVE_FOLDER_PLACE_KEY = "desktop_sram_dir_place";
// the settings key of the earlier save folders, newest first, each a list of the same two
constexpr const char* EARLIER_SAVE_FOLDERS_KEY = "desktop_earlier_sram_dirs";

// Linux: the folder's path from its drive's root, which changes when the drive goes and leaves its mount point behind; empty when unknown
std::string PlaceInFileSystem(const std::filesystem::path& folder);
// the same path on the same drive, by the text alone; an unknown place is any
bool IsSameFolder(const SaveFolder& a, const SaveFolder& b);
// it's a folder now, on its drive
bool IsThere(const SaveFolder& folder);
// Before sram_dir becomes [folder] (UTF-8, empty for none): stores its place, and the folder it replaces among the earlier ones.
void RememberSaveFolder(Settings& settings, const std::string& folder);

// two ROMs' paths (UTF-8) whose saves would be one file in a shared folder; case doesn't count, as some drives ignore it
bool SharesSaveName(std::string_view romA, std::string_view romB);
#ifdef _WIN32
// capitals and the kind of slash make no other file on Windows
bool IsSamePath(std::string_view a, std::string_view b);
#endif
bool EqualsIgnoringCase(std::string_view a, std::string_view b);
// Whether [file], which isn't there, may be on a drive that isn't connected, rather than moved; [mountTable] lists the system's own drives.
bool IsOnMissingDrive(const std::filesystem::path& file, const char* mountTable = "/etc/fstab");

// an empty save; false when it can't be made or something has that name by now
bool MakeNewSave(const std::filesystem::path& file);

}
