// The savestate slots' files: the names of the app's SaveStateFileNamesTest.kt, and the pictures of both systems
#include <filesystem>
#include <string>
#include <vector>

#include "FileUtil.h"
#include "ImageFile.h"
#include "SaveSlots.h"
#include "Settings.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

SaveSlots SlotsOf(const char* rom, RomSystem system, const fs::path& profile = "profile")
{
    SaveSlots slots;
    slots.SetGame(fs::path("melonade-none") / rom, system, {}, profile);
    return slots;
}

std::string FileOf(const char* rom, RomSystem system, int slot)
{
    return PathToUtf8(SlotsOf(rom, system).StatePath(slot).filename());
}

// a profile of its own, gone with the test
struct Profile
{
    explicit Profile(const char* name) : Root(fs::temp_directory_path() / (std::string("melonade-tests-slots-") + name)) { Remove(); }
    ~Profile() { Remove(); }
    void Remove() const
    {
        std::error_code error;
        RemoveTree(Root, error);
    }
    const fs::path Root;
};

}

TEST(SaveSlots, dsSlotKeepsTheOldName)
{
    CHECK("Game.ml0" == FileOf("Game.nds", RomSystem::Ds, 0));
    CHECK("Game.ml8" == FileOf("Game.nds", RomSystem::Ds, 8));
}

TEST(SaveSlots, gbaSlotCarriesTheSystem)
{
    CHECK("Game.gba.ml0" == FileOf("Game.gba", RomSystem::Gba, 0));
    CHECK("Game.gba.ml8" == FileOf("Game.gba", RomSystem::Gba, 8));
    CHECK("Game (USA) [!].gba.ml1" == FileOf("Game (USA) [!].gba", RomSystem::Gba, 1));
    // an archive's own name counts, not its entry's
    CHECK("Game v1.2.gba.ml3" == FileOf("Game v1.2.7z", RomSystem::Gba, 3));
    CHECK("Game.gba.ml0 \xe2\x80\x93 .ml8" == SlotsOf("Game.zip", RomSystem::Gba).FileNames());
}

TEST(SaveSlots, oneNameInBothSystemsSharesNoFile)
{
    SaveSlots ds = SlotsOf("Game.nds", RomSystem::Ds), gba = SlotsOf("Game.gba", RomSystem::Gba);
    for (int slot = 0; slot < SaveSlots::kCount; slot++)
    {
        CHECK(ds.StatePath(slot) != gba.StatePath(slot));
        CHECK(ds.StatePath(slot).parent_path() == gba.StatePath(slot).parent_path());
        CHECK(ds.ScreenshotPath(slot) != gba.ScreenshotPath(slot));
    }
}

TEST(SaveSlots, aGbaPictureIsTheFrameAsItIs)
{
    Profile profile("gba");
    SaveSlots slots = SlotsOf("Game.gba", RomSystem::Gba, profile.Root);
    std::vector<melonDS::u8> frame(240 * 160 * 4, 255);
    for (size_t i = 0; i < frame.size(); i += 4)
        frame[i] = (melonDS::u8)(i / 4 % 240);
    CHECK(!slots.WriteOneScreenshot(2, frame, 240, 161));
    CHECK(slots.WriteOneScreenshot(2, frame, 240, 160));
    std::vector<melonDS::u8> read;
    int width = 0, height = 0;
    CHECK(ReadImage(slots.ScreenshotPath(2), read, width, height));
    CHECK(width == 240 && height == 160);
    CHECK(read == frame);
}

TEST(SaveSlots, aDsPictureIsBothScreens)
{
    Profile profile("ds");
    SaveSlots slots = SlotsOf("Game.nds", RomSystem::Ds, profile.Root);
    CHECK(slots.WriteScreenshot(0, std::vector<melonDS::u8>(512 * 772 * 4, 255), 512, 772, 256, 0, 0, 0));
    int width = 0, height = 0;
    CHECK(ReadImageSize(slots.ScreenshotPath(0), width, height));
    CHECK(width == 256 && height == 384);
}

}
