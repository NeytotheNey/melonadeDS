#include "FileUtil.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <fstream>

namespace fs = std::filesystem;

namespace Frontend
{

bool WriteFileAtomically(const fs::path& file, const void* data, size_t size, const char* tempSuffix)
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
    return ok;
}

}
