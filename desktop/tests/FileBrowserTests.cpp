// The in-app file browser's listing, its start folder and the removable drives
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "FileBrowser.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

// a folder of its own for each test, gone after it
struct TempFolder
{
    explicit TempFolder(const std::string& name) : Path(fs::temp_directory_path() / ("melonade-tests-browser-" + name))
    {
        std::error_code error;
        fs::remove_all(Path, error);
        fs::create_directories(Path);
    }
    ~TempFolder()
    {
        std::error_code error;
        fs::remove_all(Path, error);
    }
    void File(const std::string& name) const { std::ofstream(Path / name) << "x"; }

    fs::path Path;
};

std::string Names(const std::vector<BrowserEntry>& entries)
{
    std::string names;
    for (const BrowserEntry& entry : entries)
        names += (names.empty() ? "" : " ") + entry.Name + (entry.IsFolder ? "/" : "");
    return names;
}

}

TEST(FileBrowser, foldersComeFirstEachByNameInAnyCase)
{
    TempFolder root("order");
    fs::create_directories(root.Path / "zelda");
    fs::create_directories(root.Path / "Mario");
    fs::create_directories(root.Path / "advance");
    root.File("b.NDS");
    root.File("a.nds");
    root.File("C.zip");
    std::vector<BrowserEntry> entries;
    CHECK(ListBrowserFolder(root.Path, {"nds", "zip"}, entries));
    CHECK(std::string("advance/ Mario/ zelda/ a.nds b.NDS C.zip") == Names(entries));
    CHECK(entries[0].Path == root.Path / "advance");
}

TEST(FileBrowser, otherFilesHiddenOnesAndBrokenLinksAreLeftOut)
{
    TempFolder root("filter");
    fs::create_directories(root.Path / ".config");
    root.File(".hidden.nds");
    root.File("save.sav");
    root.File("nds");
    root.File("game.nds");
    fs::create_symlink(root.Path / "gone", root.Path / "broken.nds");
    std::vector<BrowserEntry> entries;
    CHECK(ListBrowserFolder(root.Path, {"nds"}, entries));
    CHECK(std::string("game.nds") == Names(entries));
}

TEST(FileBrowser, aFolderPickListsLinkedFoldersAndNoFiles)
{
    TempFolder root("folders");
    fs::create_directories(root.Path / "roms");
    fs::create_directory_symlink(root.Path / "roms", root.Path / "linked");
    root.File("game.nds");
    std::vector<BrowserEntry> entries;
    CHECK(ListBrowserFolder(root.Path, {}, entries));
    CHECK(std::string("linked/ roms/") == Names(entries));
}

TEST(FileBrowser, anUnreadableOrMissingFolderIsEmptyAndSaysSo)
{
    TempFolder root("unreadable");
    fs::create_directories(root.Path / "closed" / "inside");
    std::vector<BrowserEntry> entries {{"/old", "old", true}};
    CHECK(!ListBrowserFolder(root.Path / "gone", {}, entries));
    CHECK(entries.empty());
    // root reads every folder
    if (geteuid() == 0)
        return;
    fs::permissions(root.Path / "closed", fs::perms::none);
    bool isReadable = ListBrowserFolder(root.Path / "closed", {}, entries);
    fs::permissions(root.Path / "closed", fs::perms::owner_all);
    CHECK(!isReadable);
    CHECK(entries.empty());
}

TEST(FileBrowser, itStartsInTheFolderGivenOrAtHome)
{
    TempFolder root("start");
    root.File("game.nds");
    CHECK(BrowserStart(root.Path.string(), "/home/x") == root.Path);
    CHECK(BrowserStart("", "/home/x") == fs::path("/home/x"));
    CHECK(BrowserStart((root.Path / "gone").string(), "/home/x") == fs::path("/home/x"));
    CHECK(BrowserStart((root.Path / "game.nds").string(), "/home/x") == fs::path("/home/x"));
}

// a last slash or a dot would be a step of its own on the way up
TEST(FileBrowser, goingUpFromTheStartFolderReachesItsParent)
{
    TempFolder root("up");
    CHECK(BrowserStart(root.Path.string() + "/", "/home/x").parent_path() == root.Path.parent_path());
    CHECK(BrowserStart(root.Path.string() + "/.", "/home/x").parent_path() == root.Path.parent_path());
    CHECK(BrowserStart("/", "/home/x") == fs::path("/"));
}

TEST(FileBrowser, aFolderIsInItselfAndItsParentsOnly)
{
    CHECK(IsInFolder("/home/deck", "/home/deck"));
    CHECK(IsInFolder("/home/deck/roms/ds", "/home/deck"));
    CHECK(!IsInFolder("/home/deckard", "/home/deck"));
    CHECK(!IsInFolder("/", "/home/deck"));
}

TEST(FileBrowser, theDrivesAreTheMountsUnderRunMedia)
{
    TempFolder root("mounts");
    std::ofstream(root.Path / "mounts") << "/dev/nvme0n1p8 /home ext4 rw 0 0\n"
                                           "/dev/mmcblk0p1 /run/media/deck/SD\\040Card ext4 rw 0 0\n"
                                           "tmpfs /run/media tmpfs rw 0 0\n"
                                           "tmpfs /run/mediaserver tmpfs rw 0 0\n"
                                           "/dev/sda1 /run/media/usb vfat rw 0 0\n";
    std::vector<fs::path> drives = RemovableDrives((root.Path / "mounts").c_str());
    CHECK(drives.size() == 2);
    CHECK(drives[0] == fs::path("/run/media/deck/SD Card"));
    CHECK(drives[1] == fs::path("/run/media/usb"));
    CHECK(RemovableDrives((root.Path / "gone").c_str()).empty());
}

}
