#include "FileUtil.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <chrono>
#include <string>
#include <thread>
#endif

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

std::error_code LastError()
{
#ifdef _WIN32
    return {(int)GetLastError(), std::system_category()};
#else
    return {errno, std::generic_category()};
#endif
}

}

#ifdef _WIN32
namespace
{

const std::error_code IO_ERROR(ERROR_IO_DEVICE, std::system_category());
// long enough for most virus scans and backups of a small file, and short, as a refusal that lasts costs each write all of it
constexpr std::chrono::milliseconds MAX_OPEN_ELSEWHERE_WAIT(200);
constexpr std::chrono::milliseconds OPEN_ELSEWHERE_POLL(10);

bool IsNothingThere(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

// Where [path] leads through every link, which has to be there, as "\\?\C:\..." or "\\?\UNC\server\share\...", which has no length limit.
fs::path FinalPath(const fs::path& path, std::error_code& error)
{
    error.clear();
    HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        error = LastError();
        return {};
    }
    std::wstring text(32768, L'\0');
    DWORD length = GetFinalPathNameByHandleW(file, text.data(), (DWORD)text.size(), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!length || length >= text.size())
        error = length ? std::make_error_code(std::errc::filename_too_long) : LastError();
    CloseHandle(file);
    if (error)
        return {};
    text.resize(length);
    return text;
}

// FinalPath's result as paths are usually written
fs::path UsualForm(const fs::path& path)
{
    const std::wstring& text = path.native();
    if (text.starts_with(L"\\\\?\\UNC\\"))
        return L"\\" + text.substr(7);
    return text.starts_with(L"\\\\?\\") ? text.substr(4) : text;
}

// [temp] in place of [file] in one step, tried again for up to [wait] while another program has [file] open
std::error_code Replace(const fs::path& temp, const fs::path& file, std::chrono::milliseconds wait)
{
    auto until = std::chrono::steady_clock::now() + wait;
    while (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        std::error_code error = LastError();
        bool isMaybeOpen = error.value() == ERROR_ACCESS_DENIED || error.value() == ERROR_SHARING_VIOLATION;
        if (!isMaybeOpen || std::chrono::steady_clock::now() >= until)
            return error;
        std::this_thread::sleep_for(OPEN_ELSEWHERE_POLL);
    }
    return {};
}

}
#else
static const std::error_code IO_ERROR(EIO, std::generic_category());
#endif

bool IsNetworkPath(const fs::path& path)
{
#ifdef _WIN32
    const std::wstring& text = path.native();
    return text.size() > 2 && (text[0] == L'\\' || text[0] == L'/') && (text[1] == L'\\' || text[1] == L'/');
#else
    return false;
#endif
}

fs::path AbsolutePath(const fs::path& path, std::error_code& error)
{
    if (!IsNetworkPath(path))
        return fs::absolute(path, error);
    error.clear();
    return path;
}

fs::path NormalPath(const fs::path& path)
{
#ifdef _WIN32
    if (IsNetworkPath(path))
    {
        std::wstring text(32768, L'\0');
        DWORD length = GetFullPathNameW(path.c_str(), (DWORD)text.size(), text.data(), nullptr);
        if (!length || length >= text.size())
            return path;
        text.resize(length);
        return text;
    }
#endif
    return path.lexically_normal();
}

fs::path ResolvedPath(const fs::path& path, std::error_code& error)
{
#ifdef _WIN32
    fs::path whole = AbsolutePath(path, error);
    if (error)
        return {};
    whole = NormalPath(whole);
    fs::path resolved = FinalPath(whole, error);
    if (!error)
        return UsualForm(resolved);
    // a file that isn't there yet, by its folder
    resolved = FinalPath(whole.parent_path(), error);
    if (!error)
        return UsualForm(resolved) / whole.filename();
    error.clear();
    return whole;
#else
    return fs::weakly_canonical(path, error);
#endif
}

bool IsLink(const fs::path& path)
{
#ifdef _WIN32
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(path.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return true;
    FindClose(find);
    // (a cloud folder's own files aren't behind a link)
    return IsReparseTagNameSurrogate(data.dwReserved0);
#else
    std::error_code error;
    return fs::is_symlink(path, error);
#endif
}

uintmax_t RemoveTree(const fs::path& path, std::error_code& error)
{
#ifdef _WIN32
    error.clear();
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        if (DWORD reason = GetLastError(); !IsNothingThere(reason))
            error = {(int)reason, std::system_category()};
        return 0;
    }
    uintmax_t removed = 0;
    bool isFolder = attributes & FILE_ATTRIBUTE_DIRECTORY;
    if (isFolder && !IsLink(path))
    {
        for (fs::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
        {
            removed += RemoveTree(it->path(), error);
            if (error)
                return removed;
        }
        if (error)
            return removed;
    }
    if (isFolder ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str()))
        return removed + 1;
    error = LastError();
    return removed;
#else
    return fs::remove_all(path, error);
#endif
}

bool IsMissing(const fs::path& path)
{
#ifdef _WIN32
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && IsNothingThere(GetLastError());
#else
    std::error_code error;
    return fs::symlink_status(path, error).type() == fs::file_type::not_found;
#endif
}

bool IsFolder(const fs::path& path)
{
#ifdef _WIN32
    if (IsNetworkPath(path))
    {
        DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
    }
#endif
    std::error_code error;
    return fs::is_directory(path, error);
}

void MakeFolders(const fs::path& folder, std::error_code& error)
{
    error.clear();
    if (folder.empty() || IsFolder(folder))
        return;
    fs::path parent = folder.parent_path();
    if (parent != folder)
        MakeFolders(parent, error);
    if (!error)
        fs::create_directory(folder, error);
}

bool IsOnLocalDisk(const fs::path& path)
{
#ifdef _WIN32
    if (IsNetworkPath(path))
        return false;
    std::wstring volume(32768, L'\0');
    if (!GetVolumePathNameW(path.c_str(), volume.data(), (DWORD)volume.size()))
        return false;
    UINT type = GetDriveTypeW(volume.c_str());
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
#else
    // ext2 to ext4, btrfs, XFS, F2FS, bcachefs, ZFS, FAT, exFAT, NTFS, tmpfs and overlayfs
    constexpr uint32_t LOCAL[] = {0xEF53, 0x9123683E, 0x58465342, 0xF2F52010, 0xCA451A4E, 0x2FC12FC1, 0x4D44, 0x2011BAB0, 0x7366746E, 0x01021994,
        0x794C7630};
    struct statfs info;
    return statfs(path.c_str(), &info) == 0 && std::ranges::find(LOCAL, (uint32_t)info.f_type) != std::end(LOCAL);
#endif
}

bool IsProcessRunning(int id)
{
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)id);
    if (!process)
        return GetLastError() != ERROR_INVALID_PARAMETER;
    // one that ended is still there while someone holds it
    bool hasEnded = WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
    CloseHandle(process);
    return !hasEnded;
#else
    return kill(id, 0) == 0 || errno != ESRCH;
#endif
}

uint64_t FileSize(const fs::path& path, std::error_code& error)
{
#ifdef _WIN32
    error.clear();
    HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
        nullptr);
    LARGE_INTEGER size {};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size))
        error = LastError();
    if (file != INVALID_HANDLE_VALUE)
        CloseHandle(file);
    return (uint64_t)size.QuadPart;
#else
    return fs::file_size(path, error);
#endif
}

fs::path WriteTarget(const fs::path& file, std::error_code& error)
{
    error.clear();
#ifdef _WIN32
    DWORD attributes = GetFileAttributesW(file.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        if (DWORD reason = GetLastError(); !IsNothingThere(reason))
            error = {(int)reason, std::system_category()};
        return file;
    }
    fs::path target = IsLink(file) ? FinalPath(file, error) : file;
    bool isFile = error || !(GetFileAttributesW(target.c_str()) & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE));
#else
    fs::file_status status = fs::symlink_status(file, error);
    if (status.type() == fs::file_type::not_found)
        error.clear();
    if (error || status.type() == fs::file_type::not_found)
        return file;
    fs::path target = fs::is_symlink(status) ? fs::canonical(file, error) : file;
    bool isFile = error || fs::is_regular_file(target, error);
#endif
    if (!error && !isFile)
        error = std::make_error_code(std::errc::invalid_argument);
    return target;
}

bool IsDeadLink(const fs::path& file)
{
    std::error_code error;
    if (IsLink(file))
        (void)WriteTarget(file, error);
    return (bool)error;
}

bool EnsureFile(const fs::path& file)
{
    if (IsDeadLink(file))
        return false;
    std::error_code error;
    // (appending, so a file that only seemed missing keeps what it has)
    return fs::exists(file, error) || std::ofstream(file, std::ios::binary | std::ios::app).is_open();
}

FlushResult FlushToDisk(const fs::path& path)
{
#ifdef _WIN32
    if (IsFolder(path))
        return FlushResult::Done;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return FlushResult::NotOpened;
    // some network file systems can't flush, and say so
    bool ok = FlushFileBuffers(file) || GetLastError() == ERROR_INVALID_FUNCTION || GetLastError() == ERROR_NOT_SUPPORTED;
    CloseHandle(file);
    return ok ? FlushResult::Done : FlushResult::Failed;
#else
    int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return FlushResult::NotOpened;
    // some network file systems can't flush a folder, and say so
    bool ok = fsync(file) == 0 || errno == EINVAL || errno == ENOTSUP;
    close(file);
    return ok ? FlushResult::Done : FlushResult::Failed;
#endif
}

bool CanWrite(const fs::path& file)
{
#ifdef _WIN32
    auto until = std::chrono::steady_clock::now() + MAX_OPEN_ELSEWHERE_WAIT;
    HANDLE opened;
    while ((opened = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr))
        == INVALID_HANDLE_VALUE)
    {
        // (on a share this error can hide that the file is read-only, so only an open that works says yes)
        if (GetLastError() != ERROR_SHARING_VIOLATION || std::chrono::steady_clock::now() >= until)
            return false;
        std::this_thread::sleep_for(OPEN_ELSEWHERE_POLL);
    }
    CloseHandle(opened);
    return true;
#else
    return std::fstream(file, std::ios::binary | std::ios::in | std::ios::out).is_open();
#endif
}

bool CanWriteIn(const fs::path& folder)
{
    fs::path probe = folder / "write-test";
    if (!WriteFileAtomically(probe, "", 0))
        return false;
    std::error_code ec;
    fs::remove(probe, ec);
    return true;
}

bool WriteFileAtomically(const fs::path& file, const void* data, size_t size, const char* tempSuffix, bool isDurable, std::error_code* refusal)
{
    std::error_code ec, refused;
    MakeFolders(file.parent_path(), ec);
    fs::path temp = file;
    temp += tempSuffix;
    bool ok;
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open())
            refused = LastError();
        out.write((const char*)data, (std::streamsize)size);
        // the last of it is only written when the file closes, so that's what's checked: a cut file never replaces the old one
        out.close();
        ok = !out.fail();
    }
    if (ok && isDurable)
    {
        FlushResult flushed = FlushToDisk(temp);
        ok = flushed == FlushResult::Done;
        if (flushed == FlushResult::NotOpened)
            refused = LastError();
    }
    // a failing disk, unless only the rename below says it
    if (refused == IO_ERROR)
        refused.clear();
#ifdef _WIN32
    if (ok)
    {
        // (the other writes may be the UI thread's, which doesn't wait)
        refused = Replace(temp, file, isDurable ? MAX_OPEN_ELSEWHERE_WAIT : std::chrono::milliseconds(0));
        ok = !refused;
    }
    // (libstdc++'s remove doesn't find a "\\?\UNC\" path, which WriteTarget gives for a link to a share)
    if (!ok)
        DeleteFileW(temp.c_str());
#else
    // rename replaces the old file in one step
    if (ok)
    {
        // the others who may write the old file may write the new one
        struct stat old;
        if (stat(file.c_str(), &old) == 0 && S_ISREG(old.st_mode))
        {
            // (only root can give a file away, but anyone to a group of their own)
            if (chown(temp.c_str(), old.st_uid, old.st_gid) != 0)
                ec.assign(chown(temp.c_str(), (uid_t)-1, old.st_gid), std::generic_category());
            fs::permissions(temp, (fs::perms)(old.st_mode & 07777), ec);
        }
        fs::rename(temp, file, refused);
        ok = !refused;
    }
    if (!ok)
        fs::remove(temp, ec);
#endif
    if (ok && isDurable)
        (void)FlushToDisk(file.has_parent_path() ? file.parent_path() : "."); // (the new file is in place either way)
    if (refusal)
        *refusal = refused;
    return ok;
}

}
