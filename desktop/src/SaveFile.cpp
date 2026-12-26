// The desktop's write of a game's save (PlatformAndroid.h): a new file that replaces the old one in one step.
#ifdef _WIN32
#include <windows.h>
#endif
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "FileUtil.h"
#include "Platform.h"
#include "PlatformAndroid.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace melonDS::Platform
{

namespace
{

// Whether the folder or the file system refuses a new file or its rename; a full or failing disk isn't one, or the good save would be emptied
bool IsReplaceRefused(const std::error_code& refusal)
{
#ifdef _WIN32
    // (a temp file's name that is too long gives one of the last four)
    constexpr DWORD REFUSALS[] = {ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION, ERROR_INVALID_FUNCTION, ERROR_NOT_SUPPORTED, ERROR_NOT_SAME_DEVICE,
        ERROR_IO_DEVICE, ERROR_FILE_NOT_FOUND, ERROR_PATH_NOT_FOUND, ERROR_INVALID_NAME, ERROR_FILENAME_EXCED_RANGE};
    return std::ranges::find(REFUSALS, (DWORD)refusal.value()) != std::end(REFUSALS);
#else
    // (busy: a file mounted by itself; cross-device: file systems made of several disks; I/O error: network mounts that can't rename;
    // not found: shares that hide some names)
    constexpr std::errc REFUSALS[] = {std::errc::permission_denied, std::errc::operation_not_permitted, std::errc::read_only_file_system,
        std::errc::filename_too_long, std::errc::device_or_resource_busy, std::errc::cross_device_link, std::errc::function_not_supported,
        std::errc::operation_not_supported, std::errc::io_error, std::errc::no_such_file_or_directory};
    return std::ranges::any_of(REFUSALS, [&](std::errc reason) { return refusal == reason; });
#endif
}

bool WriteInPlace(const std::string& path, const u8* data, u32 length)
{
    FileHandle* f = OpenFile(path, FileMode::Write);
    if (!f)
        return false;
    bool written = FileWrite(data, length, 1, f) == 1;
    bool closed = CloseFile(f);
    return written && closed;
}

}

bool WriteSaveFile(const std::string& path, const u8* data, u32 length)
{
    std::error_code error;
    fs::path target = Frontend::WriteTarget(Frontend::PathFromUtf8(path), error);
    // a dead link or a device: there is no old save to keep whole
    if (error)
        return WriteInPlace(path, data, length);
    // a folder whose drive is away isn't made again, or the save would end up under the drive
    if (target.has_parent_path() && !Frontend::IsFolder(target.parent_path()))
        return false;
    // a rename would replace a read-only save too
    if (!Frontend::IsMissing(target) && !std::fstream(target, std::ios::binary | std::ios::in | std::ios::out).is_open())
        return false;

    // (another melonadeDS may write the same save)
    std::string tempSuffix = "." + std::to_string(getpid()) + ".tmp";
    std::error_code refusal;
    if (Frontend::WriteFileAtomically(target, data, length, tempSuffix.c_str(), true, &refusal))
        return true;
    if (!IsReplaceRefused(refusal))
        return false;
    Log(LogLevel::Warn, "save: %s can't be replaced (%s), so it's written in place\n", path.c_str(), refusal.message().c_str());
    return WriteInPlace(path, data, length);
}

}
