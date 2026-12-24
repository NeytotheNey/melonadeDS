// What the in-app file browser (ui/FileBrowserScreen.cpp) lists: a folder's contents and the places to start from.
#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Frontend
{

struct BrowserEntry
{
    std::filesystem::path Path;
    std::string Name; // UTF-8
    bool IsFolder = false;
};

// [name] in one line: a file's name can have line breaks and other control characters, which show as "?"
std::string ShownName(const std::string& name);
// The folders and the files with one of [extensions] (lower case, no dot) in [folder], folders first, by name; false when it can't be read.
bool ListBrowserFolder(const std::filesystem::path& folder, const std::vector<std::string>& extensions, std::vector<BrowserEntry>& entries);
struct BrowserListing
{
    std::filesystem::path Folder;
    std::vector<BrowserEntry> Entries;
    bool IsReadable = false;
};
// ListBrowserFolder's result for [folder], or for [fallback], unless that's empty, when [folder] isn't one.
BrowserListing ReadBrowserFolder(const std::filesystem::path& folder, const std::vector<std::string>& extensions, const std::filesystem::path& fallback);

// Reads a folder on a thread of its own, which nothing waits for: a network drive whose server is gone can block it for good.
class FolderReader
{
public:
    // starts [read], which must hold all it uses by value; the result of an earlier one is dropped
    void Start(std::function<BrowserListing()> read);
    // true once the result is there, waiting at most [timeout] for it
    bool Take(BrowserListing& listing, std::chrono::milliseconds timeout);

private:
    struct Job;
    std::shared_ptr<Job> Current; // shared with its thread
};

// the folder a browser opens in, as a clean absolute path that isn't looked at yet: [start], or [home] when that's empty
std::filesystem::path BrowserStart(const std::string& start, const std::filesystem::path& home);
bool IsInFolder(const std::filesystem::path& path, const std::filesystem::path& folder);
std::filesystem::path HomeFolder();
// Linux: the drives mounted under /run/media, as [mountsFile] lists them; the drives themselves aren't touched
std::vector<std::filesystem::path> RemovableDrives(const char* mountsFile = "/proc/self/mounts");

}
