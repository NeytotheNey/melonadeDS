// The Linux paths of the library's folders, the save slots' screenshot folder and the ROM file opener: "/" separators, UTF-8 names in
// the "C" locale, and a folder where a ROM file is expected
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "Library.h"
#include "RomFile.h"
#include "SaveSlots.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

TEST(LinuxPaths, normalizedFoldersLoseTheirLastSlashButTheRootKeepsIt)
{
    CHECK(std::string("/roms/ds") == Library::NormalizePath("/roms/ds/"));
    CHECK(std::string("/a") == Library::NormalizePath("/a/"));
    CHECK(std::string("/") == Library::NormalizePath("/"));
}

TEST(LinuxPaths, sameFolderMatchesWithSlashes)
{
    CHECK(Library::SameFolder("/roms/ds/", "/roms/ds"));
    CHECK(Library::SameFolder("/roms/./ds", "/roms/ds"));
    CHECK(!Library::SameFolder("/roms/ds", "/roms/dsi"));
}

// a scanned folder's ROM is listed: its "/" path is under the folder's prefix
TEST(LinuxPaths, aScannedFoldersRomIsListed)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / "melonade-tests-library";
    fs::remove_all(root, error);
    fs::create_directories(root / "profile", error);
    fs::create_directories(root / "roms", error);
    CHECK(!error);
    {
        // a header of zeros reads as a ROM with no banner
        std::ofstream rom(root / "roms" / "game.nds", std::ios::binary);
        rom << std::string(0x200, '\0');
    }
    size_t listed = 0;
    {
        Library library;
        library.Open(root / "profile", 1);
        library.SetFolders({(root / "roms").native() + "/"}, false);
        library.Rescan();
        for (int i = 0; i < 1000 && (!library.GetProgress().Scanned || library.Busy()); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        listed = library.Entries()->size();
    }
    fs::remove_all(root, error);
    CHECK(listed == 1);
}

// Java's String.hashCode of "/melonade-test-none/states/pokémon 😀" (UTF-16, the emoji a surrogate pair), as the Windows build names
// the folder for that path
TEST(LinuxPaths, screenshotFolderOfANonAsciiNameHashesAsOnWindows)
{
    SaveSlots slots;
    slots.SetGame("/roms/Pok\xc3\xa9mon \xf0\x9f\x98\x80.nds", "/melonade-test-none/States", "/profile");
    CHECK(std::string("-349644554") == slots.ScreenshotPath(0).parent_path().filename().native());
}

TEST(LinuxPaths, aFolderIsNoRomFile)
{
    std::error_code error;
    fs::path dir = fs::temp_directory_path(error) / "melonade-tests-romdir.nds";
    fs::create_directories(dir, error);
    CHECK(!error);
    CHECK(OpenRomFile(dir) == nullptr);
    fs::remove(dir, error);
}

}
