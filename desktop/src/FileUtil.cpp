#include "FileUtil.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

#include <fstream>

namespace fs = std::filesystem;

namespace Frontend
{

FlushResult FlushToDisk(const fs::path& path)
{
#ifdef _WIN32
    std::error_code ec;
    if (fs::is_directory(path, ec))
        return FlushResult::Done;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return FlushResult::NotOpened;
    bool ok = FlushFileBuffers(file);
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

bool WriteFileAtomically(const fs::path& file, const void* data, size_t size, const char* tempSuffix, bool isDurable)
{
    std::error_code ec;
    if (!file.parent_path().empty())
        fs::create_directories(file.parent_path(), ec);
    fs::path temp = file;
    temp += tempSuffix;
    bool ok;
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write((const char*)data, (std::streamsize)size);
        // the last of it is only written when the file closes, so that's what's checked: a cut file never replaces the old one
        out.close();
        ok = !out.fail();
    }
    ok = ok && (!isDurable || FlushToDisk(temp) == FlushResult::Done);
#ifdef _WIN32
    // MoveFileEx replaces the old file in one step
    ok = ok && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    // rename replaces the old file in one step
    if (ok)
    {
        fs::rename(temp, file, ec);
        ok = !ec;
    }
#endif
    if (!ok)
        fs::remove(temp, ec);
    else if (isDurable)
        (void)FlushToDisk(file.has_parent_path() ? file.parent_path() : "."); // (the new file is in place either way)
    return ok;
}

}
