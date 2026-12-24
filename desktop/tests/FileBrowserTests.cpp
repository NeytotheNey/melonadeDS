// The in-app file browser's listing, its start folder and the removable drives
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "FileBrowser.h"
#include "FileUtil.h"
#include "Test.h"
#include "TestLinks.h"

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
        RemoveTree(Path, error);
        fs::create_directories(Path);
    }
    ~TempFolder()
    {
        std::error_code error;
        RemoveTree(Path, error);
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
#ifndef _WIN32
    // (libstdc++ can't tell a broken link from a file on Windows)
    fs::create_symlink(root.Path / "gone", root.Path / "broken.nds");
#endif
    std::vector<BrowserEntry> entries;
    CHECK(ListBrowserFolder(root.Path, {"nds"}, entries));
    CHECK(std::string("game.nds") == Names(entries));
}

TEST(FileBrowser, aFolderPickListsLinkedFoldersAndNoFiles)
{
    TempFolder root("folders");
    fs::create_directories(root.Path / "roms");
    if (!MakeLink(root.Path / "roms", root.Path / "linked", true))
        return;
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
#ifndef _WIN32
    // root reads every folder
    if (geteuid() == 0)
        return;
    fs::permissions(root.Path / "closed", fs::perms::none);
    bool isReadable = ListBrowserFolder(root.Path / "closed", {}, entries);
    fs::permissions(root.Path / "closed", fs::perms::owner_all);
    CHECK(!isReadable);
    CHECK(entries.empty());
#endif
}

TEST(FileBrowser, aShownNameHasNoControlCharacters)
{
    CHECK(std::string("a?b?c?.nds") == ShownName("a\nb\tc\x7f.nds"));
    CHECK(std::string("line?two") == ShownName("line\xc2\x85two"));
    CHECK(std::string("Pok\xc3\xa9mon \xe6\x97\xa5\xe6\x9c\xac \xc2\xa0.nds") == ShownName("Pok\xc3\xa9mon \xe6\x97\xa5\xe6\x9c\xac \xc2\xa0.nds"));
    CHECK(std::string("\xc2") == ShownName("\xc2"));
}

TEST(FileBrowser, itStartsInTheFolderGivenOrAtHome)
{
    TempFolder root("start");
    fs::create_directories(root.Path / "home" / "roms");
    root.File("game.nds");
    fs::path home = root.Path / "home";
    CHECK(BrowserStart("", home) == home);
    CHECK(BrowserStart((root.Path / "gone").string(), home) == root.Path / "gone");
    CHECK(ReadBrowserFolder(root.Path, {}, home).Folder == root.Path);
    CHECK(ReadBrowserFolder(root.Path / "game.nds", {}, home).Folder == home);
    BrowserListing gone = ReadBrowserFolder(root.Path / "gone", {}, home);
    CHECK(gone.Folder == home);
    CHECK(gone.IsReadable);
    CHECK(std::string("roms/") == Names(gone.Entries));
    // a folder the user went to stays shown, as one that can't be read
    BrowserListing kept = ReadBrowserFolder(root.Path / "gone", {}, {});
    CHECK(kept.Folder == root.Path / "gone");
    CHECK(!kept.IsReadable);
}

TEST(FileBrowser, aBlockedReadHoldsNothingUpAndItsLateResultIsDropped)
{
    std::promise<void> release, ended;
    std::shared_future<void> released = release.get_future().share();
    BrowserListing listing;
    {
        FolderReader reader;
        CHECK(!reader.Take(listing, std::chrono::milliseconds(0)));
        reader.Start([released, &ended]
        {
            released.wait();
            ended.set_value_at_thread_exit();
            return BrowserListing {"/nas", {}, true};
        });
        CHECK(!reader.Take(listing, std::chrono::milliseconds(10)));
        reader.Start([] { return BrowserListing {"/home", {}, true}; });
        CHECK(reader.Take(listing, std::chrono::seconds(10)));
        CHECK(listing.Folder == fs::path("/home"));
        CHECK(!reader.Take(listing, std::chrono::milliseconds(0)));
    }
    // the blocked read ends after its reader is gone
    release.set_value();
    ended.get_future().wait();
    CHECK(listing.Folder == fs::path("/home"));
}

TEST(FileBrowser, aReadCanEndAfterItsReaderIsGone)
{
    std::promise<void> release, ended;
    std::shared_future<void> released = release.get_future().share();
    {
        FolderReader reader;
        reader.Start([released, &ended]
        {
            released.wait();
            ended.set_value_at_thread_exit();
            return BrowserListing {"/nas", {{"/nas/a", "a", true}}, true};
        });
    }
    release.set_value();
    ended.get_future().wait();
}

// a last slash or a dot would be a step of its own on the way up
TEST(FileBrowser, goingUpFromTheStartFolderReachesItsParent)
{
    TempFolder root("up");
    CHECK(BrowserStart(root.Path.string() + "/", "/home/x").parent_path() == root.Path.parent_path());
    CHECK(BrowserStart(root.Path.string() + "/.", "/home/x").parent_path() == root.Path.parent_path());
#ifdef _WIN32
    CHECK(BrowserStart("C:/", "C:\\home") == fs::path("C:\\"));
    CHECK(BrowserStart("//nas/roms/ds/", "C:\\home") == fs::path("\\\\nas\\roms\\ds"));
#else
    CHECK(BrowserStart("/", "/home/x") == fs::path("/"));
#endif
}

TEST(FileBrowser, aFolderIsInItselfAndItsParentsOnly)
{
    CHECK(IsInFolder("/home/deck", "/home/deck"));
    CHECK(IsInFolder("/home/deck/roms/ds", "/home/deck"));
    CHECK(!IsInFolder("/home/deckard", "/home/deck"));
    CHECK(!IsInFolder("/", "/home/deck"));
}

#ifndef _WIN32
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
#endif

}
