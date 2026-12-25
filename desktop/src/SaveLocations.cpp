#include "SaveLocations.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#ifdef _WIN32
#include <thread>
#endif
#include <utility>

#include "FileUtil.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// the file name without its extension, as fs::path::stem() has it
std::string_view StemOf(std::string_view path)
{
#ifdef _WIN32
    size_t slash = path.find_last_of("/\\");
#else
    size_t slash = path.rfind('/');
#endif
    std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    size_t dot = name.rfind('.');
    return dot == std::string_view::npos || dot == 0 ? name : name.substr(0, dot);
}

}

namespace SaveFiles
{

fs::path WholePath(const fs::path& path)
{
    std::error_code error;
    fs::path whole = AbsolutePath(path, error);
    return NormalPath(error ? path : whole);
}

#ifdef _WIN32
namespace
{

// FinalPath's form ("\\?\"), which WriteTarget gives for a link; the C runtime's calls behind libstdc++'s don't take it
bool IsLongForm(const fs::path& path)
{
    return path.native().starts_with(L"\\\\?\\");
}

bool RemoveFile(const fs::path& file, std::error_code& error)
{
    error.clear();
    if (DeleteFileW(file.c_str()))
        return true;
    if (const DWORD reason = GetLastError(); reason != ERROR_FILE_NOT_FOUND && reason != ERROR_PATH_NOT_FOUND)
        error = {(int)reason, std::system_category()};
    return false;
}

// A virus scanner or a sync tool has a new file open for a moment, which stops the rename.
void MoveOver(const fs::path& from, const fs::path& to, std::error_code& error)
{
    constexpr int TRIES = 6;
    for (int i = 0; i < TRIES; i++)
    {
        error.clear();
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return;
        const DWORD reason = GetLastError();
        error = {(int)reason, std::system_category()};
        if (reason != ERROR_SHARING_VIOLATION && reason != ERROR_ACCESS_DENIED && reason != ERROR_LOCK_VIOLATION)
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

}
#endif

bool IsFile(const fs::path& path)
{
#ifdef _WIN32
    if (IsLongForm(path))
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE));
    }
#endif
    std::error_code error;
    return fs::is_regular_file(path, error);
}

bool IsSameFile(const fs::path& a, const fs::path& b)
{
    std::error_code error;
    return fs::equivalent(a, b, error);
}

std::optional<uint64_t> SizeOf(const fs::path& file)
{
    std::error_code error;
    uint64_t size = FileSize(file, error);
    return error ? std::nullopt : std::optional(size);
}

int64_t TimeOf(const fs::path& file)
{
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA data {};
    if (IsLongForm(file))
    {
        // from 100 ns since 1601 to seconds since 1970
        return !GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data) ? 0
            : (int64_t)(((uint64_t)data.ftLastWriteTime.dwHighDateTime << 32 | data.ftLastWriteTime.dwLowDateTime) / 10000000) - 11644473600;
    }
#endif
    std::error_code error;
    auto time = fs::last_write_time(file, error);
    if (error)
        return 0;
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(time).time_since_epoch()).count();
}

std::optional<std::string> Read(const fs::path& file)
{
    // larger than any cart's save memory
    constexpr uint64_t MAX_BYTES = 64 * 1024 * 1024;
    std::optional<uint64_t> size = IsFile(file) ? SizeOf(file) : std::nullopt;
    if (!size || *size > MAX_BYTES)
        return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)), {});
    return in.is_open() && data.size() == *size ? std::optional(std::move(data)) : std::nullopt;
}

bool IsWritable(const fs::path& file)
{
    return std::ofstream(file, std::ios::binary | std::ios::app).is_open();
}

ReplaceResult Replace(const fs::path& file, const std::string& data, const std::function<bool()>& isAllowed)
{
    std::error_code error;
    fs::path temp = file;
    temp += ".tmp";
    auto giveUp = [&](ReplaceResult result)
    {
        std::error_code ignored;
#ifdef _WIN32
        RemoveFile(temp, ignored);
#else
        fs::remove(temp, ignored);
#endif
        return result;
    };
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(data.data(), (std::streamsize)data.size());
        // the last of it is only written when the file closes
        out.close();
        if (out.fail())
            return giveUp(ReplaceResult::Failed);
    }
    fs::file_status old = fs::status(file, error);
    if (!error && fs::exists(old))
        fs::permissions(temp, old.permissions(), error); // (some drives have none to set)
    error.clear();
    if (FlushToDisk(temp) != FlushResult::Done)
        return giveUp(ReplaceResult::Failed);
    // (the flush can take seconds, in which something else may have written the file)
    if (!isAllowed())
        return giveUp(ReplaceResult::Refused);
#ifdef _WIN32
    MoveOver(temp, file, error);
#else
    fs::rename(temp, file, error);
#endif
    if (error)
        return giveUp(ReplaceResult::Failed);
    return FlushToDisk(file.has_parent_path() ? file.parent_path() : ".") == FlushResult::Failed ? ReplaceResult::NotFlushed : ReplaceResult::Done;
}

bool IsOnDisk(const fs::path& file)
{
    return FlushToDisk(file) != FlushResult::Failed && FlushToDisk(file.has_parent_path() ? file.parent_path() : ".") != FlushResult::Failed;
}

bool WriteInPlace(const fs::path& file, const std::string& data)
{
    {
        // without cutting the file off first, so a full disk has room for it
        std::fstream out(file, std::ios::binary | std::ios::in | std::ios::out);
        out.write(data.data(), (std::streamsize)data.size());
        out.close();
        if (out.fail())
            return false;
    }
    std::error_code error;
    if (SizeOf(file) != data.size())
        fs::resize_file(file, data.size(), error);
    return !error && FlushToDisk(file) == FlushResult::Done && Read(file) == data;
}

void Remove(const fs::path& file)
{
    std::error_code error;
    // (one that isn't there is no error)
#ifdef _WIN32
    const bool isRemoved = RemoveFile(file, error);
#else
    const bool isRemoved = fs::remove(file, error);
#endif
    if (!isRemoved && error)
        fprintf(stderr, "saves: can't delete %s\n", PathToUtf8(file).c_str());
}

std::string DriveOf(const std::string& windowsPath)
{
    auto isSlash = [](char c) { return c == '\\' || c == '/'; };
    if (windowsPath.size() < 3 || !isSlash(windowsPath[0]) || !isSlash(windowsPath[1]))
        return windowsPath.substr(0, 3);
    size_t server = windowsPath.find_first_of("\\/", 2);
    size_t share = server == std::string::npos ? server : windowsPath.find_first_of("\\/", server + 1);
    return share == std::string::npos ? windowsPath + "\\" : windowsPath.substr(0, share + 1);
}

}

SaveSettings SaveSettings::Read(const Settings& settings)
{
    SaveSettings read;
    read.IsBesideRom = settings.GetBool("use_rom_dir", true);
    // the app stores a set with one folder in it
    std::vector<std::string> folders = settings.GetStringList("sram_dir");
    std::string folder = folders.empty() ? settings.GetString("sram_dir", "") : folders[0];
    if (!folder.empty())
    {
        read.Folder.Path = SaveFiles::WholePath(PathFromUtf8(folder));
        std::vector<std::string> place = settings.GetStringList(SAVE_FOLDER_PLACE_KEY);
        if (place.size() == 2 && place[0] == folder)
            read.Folder.Place = place[1];
    }
    const picojson::value* earlier = settings.Find(EARLIER_SAVE_FOLDERS_KEY);
    if (earlier && earlier->is<picojson::array>())
    {
        for (const picojson::value& item : earlier->get<picojson::array>())
        {
            const picojson::array pair = item.is<picojson::array>() ? item.get<picojson::array>() : picojson::array();
            if (pair.size() != 2 || !pair[0].is<std::string>() || !pair[1].is<std::string>() || pair[0].get<std::string>().empty())
                continue;
            read.Earlier.push_back({SaveFiles::WholePath(PathFromUtf8(pair[0].get<std::string>())), pair[1].get<std::string>()});
        }
    }
    std::string states = settings.GetString("save_state_location", "save_dir");
    read.States = states == "rom_dir" ? StateLocation::RomFolder : states == "internal_dir" ? StateLocation::Internal : StateLocation::SaveFolder;
    return read;
}

#ifdef _WIN32
// a drive that isn't connected has no folder there, and neither has a network share
std::string PlaceInFileSystem(const fs::path&)
{
    return "";
}
#else
std::string PlaceInFileSystem(const fs::path& folder)
{
    std::error_code error;
    fs::path whole = ResolvedPath(folder, error), top = whole;
    struct stat own {}, above {};
    if (error || stat(whole.c_str(), &own) != 0)
        return "";
    while (top.has_relative_path() && stat(top.parent_path().c_str(), &above) == 0 && above.st_dev == own.st_dev)
        top = top.parent_path();
    return PathToUtf8(whole.lexically_relative(top));
}
#endif

bool IsSameFolder(const SaveFolder& a, const SaveFolder& b)
{
    // a slash at the end makes no other folder
    auto text = [](const SaveFolder& folder)
    {
        std::string path = PathToUtf8(SaveFiles::WholePath(folder.Path));
        while (path.size() > 1 && (path.back() == '/' || path.back() == '\\'))
            path.pop_back();
        return path;
    };
#ifdef _WIN32
    return IsSamePath(text(a), text(b));
#else
    return text(a) == text(b) && (a.Place == b.Place || a.Place.empty() || b.Place.empty());
#endif
}

#ifdef _WIN32
bool IsSamePath(std::string_view a, std::string_view b)
{
    // (as Windows compares names: by code unit, without its rules for a language)
    const std::wstring first = PathFromUtf8(std::string(a)).make_preferred().native(), second = PathFromUtf8(std::string(b)).make_preferred().native();
    return CompareStringOrdinal(first.data(), (int)first.size(), second.data(), (int)second.size(), TRUE) == CSTR_EQUAL;
}
#endif

bool IsThere(const SaveFolder& folder)
{
    return IsFolder(folder.Path) && (folder.Place.empty() || PlaceInFileSystem(folder.Path) == folder.Place);
}

void RememberSaveFolder(Settings& settings, const std::string& folder)
{
    const SaveSettings before = SaveSettings::Read(settings);
    auto toList = [](const std::string& path, const std::string& place)
    {
        return picojson::value(picojson::array {picojson::value(path), picojson::value(place)});
    };
    // a run's own folder (--setting) is forgotten with it
    auto store = [&](const char* key, const picojson::value& value)
    {
        if (settings.IsOverridden("sram_dir"))
            settings.Override(key, value);
        else
            settings.Set(key, value);
    };
    SaveFolder now;
    if (!folder.empty())
        now = {SaveFiles::WholePath(PathFromUtf8(folder)), PlaceInFileSystem(PathFromUtf8(folder))};
    if (now.Place.empty() && IsSameFolder(now, before.Folder))
        now.Place = before.Folder.Place;
    if (!now.Place.empty() || settings.Find(SAVE_FOLDER_PLACE_KEY))
        store(SAVE_FOLDER_PLACE_KEY, now.Place.empty() ? picojson::value(picojson::array()) : toList(folder, now.Place));

    std::vector<SaveFolder> folders = before.Earlier;
    if (!before.Folder.Path.empty())
        folders.insert(folders.begin(), before.Folder);
    std::vector<SaveFolder> known;
    if (!folder.empty())
        known.push_back(now);
    picojson::array list;
    for (const SaveFolder& earlier : folders)
    {
        if (std::any_of(known.begin(), known.end(), [&](const SaveFolder& other) { return IsSameFolder(other, earlier); }))
            continue;
        known.push_back(earlier);
        list.push_back(toList(PathToUtf8(earlier.Path), earlier.Place));
    }
    if (!list.empty() || settings.Find(EARLIER_SAVE_FOLDERS_KEY))
        store(EARLIER_SAVE_FOLDERS_KEY, picojson::value(list));
}

bool EqualsIgnoringCase(std::string_view a, std::string_view b)
{
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

bool SharesSaveName(std::string_view romA, std::string_view romB)
{
    return EqualsIgnoringCase(StemOf(romA), StemOf(romB));
}

bool IsOnMissingDrive(const fs::path& file, const char* mountTable)
{
#ifdef _WIN32
    (void)mountTable;
    return !IsFolder(PathFromUtf8(SaveFiles::DriveOf(PathToUtf8(file))));
#else
    std::error_code error;
    fs::path there = file.parent_path();
    while (there.has_relative_path() && !IsFolder(there))
        there = there.parent_path();
    struct stat own {}, above {};
    const bool isMounted = there != there.parent_path() && stat(there.c_str(), &own) == 0 && stat(there.parent_path().c_str(), &above) == 0
        && own.st_dev != above.st_dev;
    // where drives are mounted: /run/media/NAME/DRIVE, /media/NAME/DRIVE or /media/DRIVE, and by hand in /mnt
    for (const fs::path root : {"/run/media", "/media", "/mnt", "/var/mnt"})
    {
        const bool isUnderRoot = std::mismatch(root.begin(), root.end(), file.begin(), file.end()).first == root.end();
        const bool isAtRoot = std::mismatch(there.begin(), there.end(), root.begin(), root.end()).first == there.end();
        // other folders in /mnt are left empty when their drive goes
        const bool isMountPoint = there.parent_path() == root && !isMounted && (root.filename() == "media" || fs::is_empty(there, error));
        if (isUnderRoot && (isAtRoot || isMountPoint))
            return true;
    }
    if (isMounted)
        return false;
    std::ifstream table(mountTable);
    for (std::string line; std::getline(table, line);)
    {
        std::istringstream fields(line);
        std::string device, place;
        if (fields >> device >> place && device[0] != '#' && place != "/" && fs::path(place) == there)
            return true;
    }
    return false;
#endif
}

bool MakeNewSave(const fs::path& file)
{
#ifdef _WIN32
    int made = _wopen(file.c_str(), _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    return made >= 0 && _close(made) == 0;
#else
    int made = open(file.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    return made >= 0 && close(made) == 0;
#endif
}

}
