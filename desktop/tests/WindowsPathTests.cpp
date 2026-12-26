// Windows' drive and network paths: the text the library, the settings and the slots' folders are stored under
#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "FileUtil.h"
#include "Library.h"
#include "SaveBackups.h"
#include "SaveSlots.h"
#include "Settings.h"
#include "Test.h"
#include "TestLinks.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

// [folder] of drive C: through this PC's own share of it; empty, and said, where that can't be reached
fs::path ByNetwork(const fs::path& folder)
{
    std::wstring drive = folder.root_name().wstring();
    fs::path shared = L"\\\\localhost\\" + drive.substr(0, 1) + L"$\\" + folder.relative_path().wstring();
    if (IsFolder(shared))
        return shared;
    printf("skipped a test: %s can't be reached\n", PathToUtf8(shared).c_str());
    return {};
}

}

TEST(WindowsPaths, aDrivesPathsKeepTheirStoredText)
{
    const std::pair<const char*, const char*> paths[] = {
        {"D:\\Roms\\DS", "D:\\Roms\\DS"}, {"D:/Roms/DS/", "D:\\Roms\\DS"}, {"D:\\Roms\\DS\\\\", "D:\\Roms\\DS"},
        {"D:\\Roms\\.\\GBA\\..\\DS", "D:\\Roms\\DS"}, {"D:\\Roms\\DS\\..", "D:\\Roms"}, {"D:\\", "D:\\"}, {"d:/", "d:\\"},
        {"D:\\Roms\\Pok\xc3\xa9mon \xe6\x97\xa5\xe6\x9c\xac", "D:\\Roms\\Pok\xc3\xa9mon \xe6\x97\xa5\xe6\x9c\xac"},
        // names Windows itself would change
        {"D:\\Roms\\nul", "D:\\Roms\\nul"}, {"D:\\Roms\\DS.", "D:\\Roms\\DS."}};
    for (const auto& [given, stored] : paths)
        CHECK(Library::NormalizePath(given) == stored);
    std::error_code error;
    CHECK(Library::NormalizePath("DS") == PathToUtf8(fs::current_path(error) / "DS"));
}

TEST(WindowsPaths, aNetworkPathKeepsItsServer)
{
    for (const char* given : {"\\\\nas\\Roms\\DS", "//nas/Roms/DS", "\\\\nas\\Roms\\DS\\", "\\\\nas\\Roms\\.\\GBA\\..\\DS"})
        CHECK(Library::NormalizePath(given) == "\\\\nas\\Roms\\DS");
    for (const char* root : {"\\\\nas\\Roms", "\\\\nas\\Roms\\", "\\\\nas\\Roms\\DS\\..", "\\\\nas\\Roms\\..\\.."})
        CHECK(Library::NormalizePath(root) == "\\\\nas\\Roms");
    CHECK(Library::SameFolder("//NAS/roms/", "\\\\nas\\Roms"));
    // the libretro art's own check that a folder stays in its place
    fs::path art = "\\\\nas\\profile\\media\\libretro";
    CHECK(NormalPath(art / "Game (USA)").parent_path() == NormalPath(art));
    CHECK(NormalPath(art / "..\\Game (USA)").parent_path() != NormalPath(art));
    CHECK(!IsNetworkPath("C:\\Roms") && !IsNetworkPath("\\Roms") && !IsNetworkPath("Roms"));
}

// Java's String.hashCode of the lowercase path, the folder existing profiles have
TEST(WindowsPaths, aSlotsPictureFolderIsNamedForItsPath)
{
    auto folderOf = [](const char* rom)
    {
        SaveSlots slots;
        slots.SetGame(PathFromUtf8(rom), RomSystem::Ds, {}, "C:\\profile");
        return PathToUtf8(slots.ScreenshotPath(0).parent_path().filename());
    };
    auto hashOf = [](const std::u16string& text)
    {
        uint32_t hash = 0;
        for (char16_t c : text)
            hash = hash * 31 + c;
        return std::to_string((int32_t)hash);
    };
    CHECK(hashOf(u"c:\\melonade-none\\pok\u00e9mon") == folderOf("C:/melonade-none/x/../Pok\xc3\x89mon.nds"));
    CHECK(hashOf(u"\\\\melonade.invalid\\roms\\game") == folderOf("\\\\melonade.invalid\\Roms\\Game.nds"));
}

TEST(WindowsPaths, aNetworkFoldersRomIsListedAndItsSaveBackedUp)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-network";
    fs::remove_all(root, error);
    fs::create_directories(root / "profile", error);
    fs::create_directories(root / "roms", error);
    // a header of zeros reads as a ROM with no banner
    std::ofstream(root / "roms" / "game.nds", std::ios::binary) << std::string(0x200, '\0');
    std::ofstream(root / "roms" / "game.sav", std::ios::binary) << "one";
    fs::path roms = ByNetwork(root / "roms");
    std::string listed;
    BackupResult backup = BackupResult::Failed;
    RestoreResult restored = RestoreResult::Failed, running = RestoreResult::Failed;
    if (!roms.empty())
    {
        {
            Library library;
            library.Open(root / "profile", 1);
            library.SetFolders({PathToUtf8(roms) + "\\"}, false);
            library.Rescan();
            for (int i = 0; i < 1000 && (!library.GetProgress().Scanned || library.Busy()); i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (library.Entries()->size() == 1)
                listed = library.Entries()->front().Path;
        }
        SaveBackups backups;
        backups.Now = [] { return BackupTime {2026, 11, 19, 11, 47, 0}; };
        backup = backups.BackUp(roms / "game.sav", 10);
        restored = backups.Restore(roms / "game.sav", "game.sav.20261119-114700.bak", 10);
        (void)backups.MarkRunning(roms / "game.sav");
        running = backups.Restore(roms / "." / "GAME.sav", "game.sav.20261119-114700.bak", 10);
    }
    fs::remove_all(root, error);
    if (roms.empty())
        return;
    CHECK(PathToUtf8(roms / "game.nds") == listed);
    CHECK(backup == BackupResult::Created);
    CHECK(restored == RestoreResult::Restored);
    CHECK(running == RestoreResult::GameRunning);
}

// a target past Windows' usual 260 characters, which only its "\\?\" form reaches
TEST(WindowsPaths, aLinkToALongPathIsWrittenAndStaysOne)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-long", longRoot = L"\\\\?\\" + root.wstring();
    fs::path folder = longRoot;
    CreateDirectoryW(folder.c_str(), nullptr);
    for (int i = 0; i < 6; i++)
    {
        folder /= std::string(50, (char)('a' + i));
        CreateDirectoryW(folder.c_str(), nullptr);
    }
    fs::path real = folder / "real.sav", save = root / "Game.sav";
    std::ofstream(real, std::ios::binary) << "one";
    bool linked = MakeLink(real, save), isWritten = false, isLink = false;
    BackupResult backup = BackupResult::Failed;
    RestoreResult restored = RestoreResult::Failed, running = RestoreResult::Failed;
    std::string text;
    if (linked)
    {
        SaveBackups backups;
        backups.Now = [second = 0]() mutable { return BackupTime {2026, 11, 19, 11, 47, second++}; };
        backup = backups.BackUp(save, 10);
        // as a save state is
        fs::path target = WriteTarget(save, error);
        isWritten = !error && WriteFileAtomically(target, "two", 3);
        restored = backups.Restore(save, "Game.sav.20261119-114700.bak", 10);
        (void)backups.MarkRunning(real);
        running = backups.Restore(save, "Game.sav.20261119-114700.bak", 10);
        isLink = IsLink(save);
        std::getline(std::ifstream(real, std::ios::binary), text);
    }
    // from the inside, as libstdc++ can't list a folder this deep
    DeleteFileW(real.c_str());
    for (; folder != longRoot; folder = folder.parent_path())
        RemoveDirectoryW(folder.c_str());
    RemoveTree(root, error);
    CHECK(real.native().size() > 300);
    CHECK(!error);
    if (!linked)
        return;
    CHECK(backup == BackupResult::Created);
    CHECK(isWritten);
    CHECK(restored == RestoreResult::Restored && text == "one");
    CHECK(running == RestoreResult::GameRunning);
    CHECK(isLink);
}

TEST(WindowsPaths, aFailedWriteThroughALinkLeavesNoTempFile)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-failed-write", real = root / "real" / "a.ml0", link = root / "a.ml0";
    for (bool isNetwork : {false, true})
    {
        RemoveTree(root, error);
        MakeFolders(root / "real", error);
        std::ofstream(real, std::ios::binary) << "old";
        fs::path folder = isNetwork ? ByNetwork(root / "real") : root / "real";
        if (folder.empty() || !MakeLink(folder / "a.ml0", link))
        {
            RemoveTree(root, error);
            return;
        }
        // a read-only file can't be replaced
        SetFileAttributesW(real.c_str(), FILE_ATTRIBUTE_READONLY);
        fs::path target = WriteTarget(link, error);
        bool hasTarget = !error, isWritten = WriteFileAtomically(target, "new", 3);
        SetFileAttributesW(real.c_str(), FILE_ATTRIBUTE_NORMAL);
        bool isTempGone = IsMissing(root / "real" / "a.ml0.tmp"), isLink = IsLink(link);
        std::string text;
        std::getline(std::ifstream(real, std::ios::binary), text);
        RemoveTree(root, error);
        CHECK(hasTarget && !isWritten);
        CHECK(isLink && text == "old");
        CHECK(isTempGone);
    }
}

// the share's own top folder, where many keep their ROMs: Windows' runtime says it isn't there
TEST(WindowsPaths, aSharesTopFolderIsAFolder)
{
    std::error_code error;
    fs::path top = ByNetwork(fs::temp_directory_path(error).root_path());
    if (top.empty())
        return;
    CHECK(IsFolder(PathFromUtf8(Library::NormalizePath(PathToUtf8(top)))));
}

}
