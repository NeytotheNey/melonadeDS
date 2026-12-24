#include "FileBrowser.h"

#ifndef _WIN32
#include <mntent.h>
#endif

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>

#include "FileUtil.h"
#include "PosixCompat.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

bool HasExtension(const fs::path& file, const std::vector<std::string>& extensions)
{
    std::string extension = PathToUtf8(file.extension());
    return std::any_of(extensions.begin(), extensions.end(),
        [&](const std::string& wanted) { return !extension.empty() && _stricmp(extension.c_str() + 1, wanted.c_str()) == 0; });
}

bool ComesBefore(const BrowserEntry& a, const BrowserEntry& b)
{
    if (a.IsFolder != b.IsFolder)
        return a.IsFolder;
    int order = _stricmp(a.Name.c_str(), b.Name.c_str());
    return order != 0 ? order < 0 : a.Name < b.Name;
}

}

std::string ShownName(const std::string& name)
{
    std::string shown;
    for (size_t i = 0; i < name.size(); i++)
    {
        unsigned char c = name[i], next = i + 1 < name.size() ? name[i + 1] : 0;
        // U+0080 to U+009F are control characters too
        bool isTwoBytes = c == 0xC2 && next >= 0x80 && next < 0xA0;
        shown += c < 0x20 || c == 0x7F || isTwoBytes ? '?' : name[i];
        i += isTwoBytes;
    }
    return shown;
}

bool ListBrowserFolder(const fs::path& folder, const std::vector<std::string>& extensions, std::vector<BrowserEntry>& entries)
{
    entries.clear();
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        std::string name = PathToUtf8(it->path().filename());
        if (name.empty() || name[0] == '.')
            continue;
        // an entry that can't be looked at (a broken link) is neither
        std::error_code entryError;
        bool isFolder = it->is_directory(entryError);
        if (isFolder || (it->is_regular_file(entryError) && HasExtension(it->path(), extensions)))
            entries.push_back({it->path(), std::move(name), isFolder});
    }
    std::sort(entries.begin(), entries.end(), ComesBefore);
    return !error;
}

BrowserListing ReadBrowserFolder(const fs::path& folder, const std::vector<std::string>& extensions, const fs::path& fallback)
{
    std::error_code error;
    BrowserListing listing;
    listing.Folder = fallback.empty() || fs::is_directory(folder, error) ? folder : fallback;
    listing.IsReadable = ListBrowserFolder(listing.Folder, extensions, listing.Entries);
    return listing;
}

struct FolderReader::Job
{
    std::mutex Lock;
    std::condition_variable Done;
    std::optional<BrowserListing> Result; // under Lock
};

void FolderReader::Start(std::function<BrowserListing()> read)
{
    Current = std::make_shared<Job>();
    std::thread([job = Current, read = std::move(read)]
    {
        BrowserListing listing = read();
        std::lock_guard guard(job->Lock);
        job->Result = std::move(listing);
        job->Done.notify_all();
    }).detach();
}

bool FolderReader::Take(BrowserListing& listing, std::chrono::milliseconds timeout)
{
    if (!Current)
        return false;
    {
        std::unique_lock lock(Current->Lock);
        if (!Current->Done.wait_for(lock, timeout, [this] { return Current->Result.has_value(); }))
            return false;
        listing = std::move(*Current->Result);
    }
    Current.reset();
    return true;
}

fs::path BrowserStart(const std::string& start, const fs::path& home)
{
    std::error_code error;
    fs::path folder = NormalPath(AbsolutePath(PathFromUtf8(start), error));
    if (start.empty() || error)
        return home;
    // without its last slash, which would be a step of its own on the way up
    return folder.has_filename() || !folder.has_relative_path() ? folder : folder.parent_path();
}

bool IsInFolder(const fs::path& path, const fs::path& folder)
{
    fs::path relative = path.lexically_relative(folder);
    return !relative.empty() && *relative.begin() != "..";
}

fs::path HomeFolder()
{
    const char* home = getenv("HOME");
    return home && *home ? fs::path(home) : fs::path("/");
}

std::vector<fs::path> RemovableDrives(const char* mountsFile)
{
    std::vector<fs::path> drives;
#ifndef _WIN32
    FILE* mounts = setmntent(mountsFile, "r");
    if (!mounts)
        return drives;
    const fs::path media = "/run/media";
    while (const mntent* mount = getmntent(mounts))
    {
        fs::path folder = mount->mnt_dir;
        if (folder != media && IsInFolder(folder, media) && std::find(drives.begin(), drives.end(), folder) == drives.end())
            drives.push_back(folder);
    }
    endmntent(mounts);
#endif
    return drives;
}

}
