// The Linux paths of the library folders, the save slots' screenshot folder, the ROM file opener and the file dialog's URIs
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "Library.h"
#include "Portal.h"
#include "RomFile.h"
#include "SaveSlots.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

// GTK's dialog also answers 2 when its window is closed, which takes a person longer than a backend that can't start
TEST(Portal, onlyAQuickResponse2SaysThatNoDialogOpened)
{
    using namespace std::chrono_literals;
    CHECK(Portal::IsFailedResponse(2, 0ms));
    CHECK(Portal::IsFailedResponse(2, 999ms));
    CHECK(!Portal::IsFailedResponse(2, 1000ms));
    CHECK(!Portal::IsFailedResponse(1, 0ms));
    CHECK(!Portal::IsFailedResponse(0, 0ms));
}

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

// Java's String.hashCode of a UTF-16 path with an emoji, as the Windows build names the folder for it
TEST(LinuxPaths, screenshotFolderOfANonAsciiNameHashesAsOnWindows)
{
    SaveSlots slots;
    slots.SetGame("/roms/Pok\xc3\xa9mon \xf0\x9f\x98\x80.nds", "/melonade-test-none/States", "/profile");
    CHECK(std::string("-349644554") == slots.ScreenshotPath(0).parent_path().filename().native());
}

// a frame at 4x with sides and margins: its screens' own pixels, averaged down to 3x (blocks of 1 and 2) and 1x
TEST(LinuxPaths, theScreensAreCutOutOfAWideFrame)
{
    constexpr int SCALE = 4, TOP_WIDTH = 300, MARGIN = 2, LEFT = 22, WIDTH = TOP_WIDTH * SCALE, HEIGHT = (386 + 2 * MARGIN) * SCALE;
    std::vector<melonDS::u8> frame((size_t)WIDTH * HEIGHT * 4, 0);
    auto fill = [&](int top, melonDS::u8 value)
    {
        for (int y = top * SCALE; y < (top + 192) * SCALE; y++)
            for (int x = LEFT * SCALE; x < (LEFT + 256) * SCALE; x++)
                frame[((size_t)y * WIDTH + x) * 4] = value;
    };
    fill(MARGIN, 100);
    fill(194 + 2 * MARGIN, 200);
    for (int outScale : {1, 3, 4})
    {
        std::vector<melonDS::u8> shot = SaveSlots::StackScreens(frame, WIDTH, HEIGHT, TOP_WIDTH, MARGIN, LEFT, MARGIN, outScale);
        size_t row = (size_t)256 * outScale * 4;
        CHECK(shot.size() == row * 384 * outScale);
        CHECK(shot[0] == 100 && shot[row - 4] == 100 && shot[row * (192 * outScale - 1)] == 100);
        CHECK(shot[row * 192 * outScale] == 200 && shot[shot.size() - 4] == 200 && shot.back() == 255);
    }
    CHECK(SaveSlots::StackScreens(frame, WIDTH, HEIGHT, TOP_WIDTH, MARGIN, LEFT, MARGIN, 5).empty());
    CHECK(SaveSlots::StackScreens(frame, WIDTH, HEIGHT - 1, TOP_WIDTH, MARGIN, LEFT, MARGIN, 1).empty());
}

// a 7z whose ROM's name has a character outside the BMP ("Game \U0001F600.nds", a surrogate pair in the 7z's UTF-16), which threw
// converting the name before; made by 7-Zip 26 from a 512-byte file of zeros
TEST(LinuxPaths, a7zEntryNameOutsideTheBmpIsReadAsUtf8)
{
    static const char archive[] =
        "\x37\x7a\xbc\xaf\x27\x1c\x00\x04\x0e\xfd\xa8\x45\x10\x00\x00\x00\x00\x00\x00\x00\x62\x00\x00\x00\x00\x00\x00\x00\x04\x20\xba\x7b"
        "\xe0\x01\xff\x00\x08\x5d\x00\x00\x6f\xfd\xfe\xb3\x5f\xa8\x00\x00\x01\x04\x06\x00\x01\x09\x10\x00\x07\x0b\x01\x00\x01\x21\x21\x01"
        "\x00\x0c\x82\x00\x00\x08\x0a\x01\x78\x75\xaa\xb2\x00\x00\x05\x01\x19\x0b\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x11\x19\x00"
        "\x47\x00\x61\x00\x6d\x00\x65\x00\x20\x00\x3d\xd8\x00\xde\x2e\x00\x6e\x00\x64\x00\x73\x00\x00\x00\x19\x02\x00\x00\x14\x0a\x01\x00"
        "\x00\x0b\xd1\x76\x97\x89\xdd\x01\x15\x06\x01\x00\x20\x80\xa4\x81\x00\x00";
    std::error_code error;
    fs::path file = fs::temp_directory_path(error) / "melonade-tests-emoji.7z";
    {
        std::ofstream out(file, std::ios::binary);
        out.write(archive, sizeof(archive) - 1);
    }
    ArchiveEntry entry;
    std::string message;
    bool found = false;
    try
    {
        found = FindRomInArchive(file, entry, message);
    }
    catch (const std::exception&)
    {
    }
    fs::remove(file, error);
    CHECK(found);
    CHECK(std::string("Game \xf0\x9f\x98\x80.nds") == entry.Name);
    CHECK(entry.Size == 512);
}

// the portal's file dialog answers with file:// URIs, percent-encoded as UTF-8
TEST(LinuxPaths, aFileUriIsDecodedToItsPath)
{
    CHECK(std::string("/roms/Pok\xc3\xa9mon 100%.nds") == Portal::PathFromFileUri("file:///roms/Pok%C3%A9mon%20100%25.nds"));
    CHECK(std::string("/a b") == Portal::PathFromFileUri("file://localhost/a%20b"));
    CHECK(std::string("/50%x") == Portal::PathFromFileUri("file:///50%x"));
    CHECK(Portal::PathFromFileUri("file://server/share/a.nds").empty());
    CHECK(Portal::PathFromFileUri("https://example.com/a.nds").empty());
    CHECK(Portal::PathFromFileUri("file:///a%00b").empty());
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
