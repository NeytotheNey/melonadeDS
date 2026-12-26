// The rule that keeps a DS and a GBA ROM off one .sav: the cases of the app's SaveFileClashTest.kt, then real folders and archives
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>

#include "FileUtil.h"
#include "Library.h"
#include "SaveClash.h"
#include "Settings.h"
#include "Test.h"
#include "miniz/miniz.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

SaveFileUser Ds(const char* fileName = "Game.nds") { return {fileName, RomSystem::Ds}; }
SaveFileUser Gba(const char* fileName = "Game.gba") { return {fileName, RomSystem::Gba}; }

// a ROM folder of its own, gone with the test
struct Folder
{
    explicit Folder(const char* name) : Root(fs::temp_directory_path() / (std::string("melonade-tests-clash-") + name))
    {
        std::error_code error;
        RemoveTree(Root, error);
        fs::create_directories(Root, error);
    }
    ~Folder()
    {
        std::error_code error;
        RemoveTree(Root, error);
    }
    void Write(const std::string& name, const std::string& data = "rom") const
    {
        std::ofstream(Root / PathFromUtf8(name), std::ios::binary) << data;
    }
    void WriteZip(const std::string& name, std::initializer_list<const char*> entries) const
    {
        mz_zip_archive zip {};
        void* data = nullptr;
        size_t size = 0;
        bool ok = mz_zip_writer_init_heap(&zip, 0, 0);
        for (const char* entry : entries)
            ok = ok && mz_zip_writer_add_mem(&zip, entry, "rom", 3, MZ_DEFAULT_COMPRESSION);
        CHECK(ok && mz_zip_writer_finalize_heap_archive(&zip, &data, &size));
        Write(name, std::string((const char*)data, size));
        mz_free(data);
        mz_zip_writer_end(&zip);
    }
    std::string Text(const std::string& name, bool isSlotRom = false) const { return FindSaveClashBeside(Root / PathFromUtf8(name), isSlotRom); }
    // the other game of the clash, or the whole text of another refusal
    std::string Clash(const std::string& name, bool isSlotRom = false) const
    {
        std::string text = Text(name, isSlotRom);
        return text.substr(0, text.find(", a game for the other system"));
    }

    fs::path Root;
};

// "g.gba", 512 zeros, made by 7-Zip 26
const std::string SEVEN_ZIP_WITH_GBA(
    "\x37\x7a\xbc\xaf\x27\x1c\x00\x04\xe1\x88\xda\x8d\x10\x00\x00\x00\x00\x00\x00\x00\x52\x00\x00\x00\x00\x00\x00\x00\xee\xe9\xd7\xc1"
    "\xe0\x01\xff\x00\x08\x5d\x00\x00\x6f\xfd\xfe\xb3\x5f\xa8\x00\x00\x01\x04\x06\x00\x01\x09\x10\x00\x07\x0b\x01\x00\x01\x21\x21\x01"
    "\x00\x0c\x82\x00\x00\x08\x0a\x01\x78\x75\xaa\xb2\x00\x00\x05\x01\x19\x0b\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x11\x0d\x00"
    "\x67\x00\x2e\x00\x67\x00\x62\x00\x61\x00\x00\x00\x14\x0a\x01\x00\x63\x32\xa9\x36\xd8\x94\xdd\x01\x15\x06\x01\x00\x20\x80\xa4\x81"
    "\x00\x00", 130);

}

// ---------- SaveFileClashTest.kt

TEST(SaveClash, bothGamesOfAClashAreRefused)
{
    std::vector<SaveFileUser> ds {Ds()}, gba {Gba()};
    CHECK(FindSaveClash(Gba(), ds) == &ds[0]);
    CHECK(FindSaveClash(Ds(), gba) == &gba[0]);
}

TEST(SaveClash, sameSystemIsNoClash)
{
    CHECK(FindSaveClash(Ds("Game.dsi"), {Ds()}) == nullptr);
}

TEST(SaveClash, otherNameIsNoClash)
{
    CHECK(FindSaveClash(Gba("Other.gba"), {Ds()}) == nullptr);
}

TEST(SaveClash, saveNamesCompareWithoutCase)
{
    CHECK(HasSameSaveName("GAME.GBA", "game.nds"));
    CHECK(!HasSameSaveName("Game 2.gba", "Game.nds"));
    CHECK(HasSameSaveName("POK\xc3\x89MON.gba", "Pok\xc3\xa9mon.nds"));
    std::vector<SaveFileUser> zip {Ds("game.zip")};
    CHECK(FindSaveClash(Gba("GAME.gba"), zip) == &zip[0]);
}

// ---------- the look at the disk

TEST(SaveClash, eachRomEndingBesideTheRomIsSeen)
{
    for (const char* ds : {"Game.nds", "game.DSI", "GAME.ids", "Game.SRL"})
    {
        Folder folder("endings");
        folder.Write("Game.gba");
        folder.Write(ds);
        CHECK(folder.Clash("Game.gba") == ds);
        CHECK(folder.Clash(ds) == "Game.gba");
    }
}

TEST(SaveClash, otherFoldersAndFilesAreNoClash)
{
    Folder folder("others");
    folder.Write("Game.gba");
    folder.Write("Game.sav");
    folder.Write("Game.v2.nds");
    folder.Write("Game");
    std::error_code error;
    fs::create_directories(folder.Root / "sub", error);
    fs::create_directories(folder.Root / "Game.nds", error); // a folder, not a ROM
    folder.Write("sub/Game.nds");
    CHECK(folder.Clash("Game.gba") == "");
    CHECK(folder.Clash("sub/Game.nds") == "");
    CHECK(folder.Clash("gone/Game.nds") == "");
}

TEST(SaveClash, aGbaRomInAnArchiveCountsOnlyWithoutADsRom)
{
    Folder folder("archives");
    folder.Write("Game.nds");
    folder.WriteZip("Game.zip", {"readme.txt", "b.GBA", "c.gba"});
    CHECK(folder.Clash("Game.nds") == "Game.zip");
    CHECK(folder.Clash("Game.zip") == "Game.nds");
    ArchiveEntry entry;
    std::string error;
    CHECK(FindRomInArchive(folder.Root / "Game.zip", entry, error) && entry.Name == "b.GBA");
    // the same game twice
    for (auto entries : {std::initializer_list<const char*> {"readme.txt", "a.nds", "b.gba"}, {"b.gba", "a.nds", "c.nds"}})
    {
        folder.WriteZip("Game.zip", entries);
        CHECK(FindRomInArchive(folder.Root / "Game.zip", entry, error) && entry.Name == "a.nds");
        CHECK(folder.Clash("Game.nds") == "");
        CHECK(folder.Clash("Game.zip") == "");
    }
    folder.Write("Game.7z", SEVEN_ZIP_WITH_GBA);
    CHECK(folder.Clash("Game.nds") == "Game.7z");
    CHECK(folder.Clash("Game.zip") == "Game.7z");
    CHECK(!folder.Clash("Game.7z").empty());
}

TEST(SaveClash, anArchiveWithoutARomIsNoClash)
{
    Folder folder("no-rom");
    folder.Write("Game.gba");
    folder.WriteZip("Game.zip", {"Game.txt"});
    CHECK(folder.Clash("Game.gba") == "");
    CHECK(folder.Clash("Game.zip") == "");
}

TEST(SaveClash, onlyAGbaStartIsRefusedWhenTheOtherSystemIsNotKnown)
{
    for (const char* archive : {"Game.zip", "Game.7z"})
    {
        Folder folder("damaged");
        folder.Write("Game.gba");
        folder.Write(archive, "damaged");
        CHECK(folder.Text("Game.gba").find(std::string(archive) + " can't be read (not a ") == 0);
        CHECK(folder.Text("Game.gba", true) == "");
        CHECK(folder.Text(archive) == "");
        folder.Write("Game.dsi");
        CHECK(folder.Clash("Game.gba") == "Game.dsi");
    }
    Folder folder("not-a-folder");
    folder.Write("file");
    CHECK(folder.Text("file/Game.gba").find("The game's folder can't be read (") == 0);
    CHECK(folder.Text("file/Game.nds") == "");
}

#ifndef _WIN32
TEST(SaveClash, aLinkToARomThatIsAwayCounts)
{
    Folder folder("away");
    folder.Write("Game.gba");
    std::error_code error;
    fs::create_symlink(folder.Root / "gone" / "Game.nds", folder.Root / "Game.nds", error);
    CHECK(!error);
    CHECK(folder.Clash("Game.gba") == "Game.nds");
    fs::remove(folder.Root / "Game.nds", error);
    fs::create_symlink(folder.Root / "gone" / "Game.zip", folder.Root / "Game.zip", error);
    CHECK(folder.Text("Game.gba").find("Game.zip can't be read (") == 0);
}
#endif

TEST(SaveClash, aSlotRomIsAGbaRomWhateverItsEnding)
{
    Folder folder("slot");
    folder.Write("Game.bin");
    CHECK(folder.Clash("Game.bin", true) == "");
    folder.Write("Game.nds");
    CHECK(folder.Clash("Game.bin", true) == "Game.nds");
    CHECK(folder.Clash("Game.bin") == "");
}

TEST(SaveClash, theTextNamesTheSaveToRename)
{
    Folder folder("text");
    folder.Write("Game v1.2.gba");
    folder.Write("Game v1.2.nds");
    CHECK(folder.Text("Game v1.2.gba").find("If Game v1.2.sav is that game's, rename it, the game's savestates and its files in save-backups too.") != std::string::npos);
}

TEST(SaveClash, aFileNotReadYetIsMarkedByItsEnding)
{
    auto entry = [](const char* path, int state, RomSystem system)
    {
        LibraryEntry e;
        e.Path = std::string("/roms/") + path;
        e.FileName = path;
        e.State = state;
        e.System = system;
        return e;
    };
    std::vector<LibraryEntry> games {entry("A.nds", LibraryEntry::kRead, RomSystem::Ds), entry("A.gba", LibraryEntry::kFailed, RomSystem::Gba),
        entry("B.nds", LibraryEntry::kNotRead, RomSystem::Ds), entry("B.gba", LibraryEntry::kRead, RomSystem::Gba),
        entry("C.zip", LibraryEntry::kNotRead, RomSystem::Ds), entry("C.gba", LibraryEntry::kRead, RomSystem::Gba)};
    MarkSaveClashes(games);
    const char* const clashes[] = {"A.gba", "A.nds", "B.gba", "B.nds", "", ""};
    for (size_t i = 0; i < games.size(); i++)
        CHECK(games[i].SaveClash == clashes[i]);
    // a folder in other letters is the same one on Windows only
    games = {entry("d/A.nds", LibraryEntry::kRead, RomSystem::Ds), entry("D/A.gba", LibraryEntry::kRead, RomSystem::Gba)};
    for (LibraryEntry& e : games)
        e.FileName = e.FileName.substr(2);
    MarkSaveClashes(games);
#ifdef _WIN32
    CHECK(games[0].SaveClash == "A.gba" && games[1].SaveClash == "A.nds");
#else
    CHECK(games[0].SaveClash.empty() && games[1].SaveClash.empty());
#endif
}

}
