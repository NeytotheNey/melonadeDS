// A GBA game's cheats: the codes and files the app takes (GbaCheatCodeTest.kt, GbaCheatFileParserTest.kt), and their place in cheats.db beside the DS ones
#include "Test.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "cheats/CheatDb.h"
#include "cheats/Cheats.h"
#include "cheats/GbaCheats.h"
#include "CheatTestFiles.h"
#include "sqlite/sqlite3.h"

using namespace Frontend;
namespace fs = std::filesystem;
using Kind = GbaCheatFile::Kind;
using Lines = std::vector<std::string>;

namespace Tests
{

namespace
{

const CheatRom GBA_ROM = {"Emerald", "BPEE", "1F1C08FB", true};

struct Folder
{
    Folder() : Dir(fs::temp_directory_path() / ("melonade-gba-cheat-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        fs::create_directories(Dir);
    }
    ~Folder()
    {
        std::error_code error;
        fs::remove_all(Dir, error);
    }
    fs::path Write(const char* name, const std::string& data) const
    {
        std::ofstream(Dir / name, std::ios::binary) << data;
        return Dir / name;
    }
    fs::path Dir;
};

// "name=code;" for each cheat, then the skipped ones' count
std::string Read(const std::string& file)
{
    GbaCheatFile parsed = ParseGbaCheats(file);
    if (parsed.Result != Kind::Cheats)
        return parsed.Result == Kind::Empty ? "empty" : parsed.Result == Kind::TooLarge ? "too large" : "unsupported";
    std::string text;
    for (const ParsedCheat& cheat : parsed.Cheats)
        text += cheat.Name + "=" + cheat.Code + ";";
    return text + std::to_string(parsed.Skipped);
}

}

TEST(GbaCheats, theThreeKindsOfLines)
{
    CHECK(GbaCheatLines("02000000:FF 02000000:FFFF 02000000:FFFFFFFF") == Lines({"02000000:FF", "02000000:FFFF", "02000000:FFFFFFFF"}));
    CHECK(GbaCheatLines("82025840 0044") == Lines({"82025840 0044"}));
    CHECK(GbaCheatLines("12345678 9abcdef0\r\n+82025840+0044") == Lines({"12345678 9ABCDEF0", "82025840 0044"}));
}

TEST(GbaCheats, whatIsNotACodeIsRefused)
{
    for (const char* text : {"", " \n+", "1234", "12345678", "12345678 9ABCDEF", "12345678 9ABCDEF0 12345678", "02000000:F", "02000000:FFF", "2000000:FF", "12345678 02000000:FF",
        "1234567G 12345678", ":FF"})
        CHECK(!GbaCheatLines(text));
    std::string most;
    for (int i = 0; i < 256; i++)
        most += "02000000:01\n";
    CHECK(GbaCheatLines(most).has_value() && !GbaCheatLines(most + "02000000:01"));
}

TEST(GbaCheats, theFormKeepsWhatIsTypedAndPutsAWholeCodeInLines)
{
    CHECK(FormatGbaCheatCode("02000000:ff 12345678 9abcdef0") == "02000000:FF\n12345678 9ABCDEF0");
    CHECK(FormatGbaCheatCode("0200-0000:f") == "02000000:F");
    CHECK(GbaCheatProblem("02000000:FF") == nullptr && GbaCheatProblem("02000000:F") != nullptr && GbaCheatProblem(" ") != nullptr);
}

TEST(GbaCheats, theKeyIsTheCodeAndTheWholeRomsChecksum)
{
    std::string header(GBA_HEADER_SIZE, 'x');
    header.replace(0xAC, 4, "BPEE");
    std::optional<CheatRom> rom = GbaCheatRom(header, 0x00ABCDEF, "Emerald");
    CHECK(rom && rom->GameCode == "BPEE" && rom->Checksum == "00ABCDEF" && rom->Name == "Emerald" && rom->IsGba);
    CHECK(!GbaCheatRom(header.substr(1), 1, ""));
}

TEST(GbaCheats, anMgbaFile)
{
    CHECK(Read("!reset\n!disabled\n# Infinite Money\n02000000:FF\n!reset\n!PARv3\n# Two Lines\n12345678 9ABCDEF0\n0FEDCBA9 87654321\n")
        == "Infinite Money=02000000:FF;Two Lines=12345678 9ABCDEF0 0FEDCBA9 87654321;0");
    CHECK(Read("# Good\n82025840 0044\n# Bad\n1234\n# No code\n") == "Good=82025840 0044;2");
    CHECK(Read("02000000:01\n02000001:02\n# Named\n02000002:03\n") == "Unnamed cheat=02000000:01 02000001:02;Named=02000002:03;0");
    CHECK(Read("\xEF\xBB\xBF# A\r\n02000000:01\r\n") == "A=02000000:01;0");
    CHECK(Read("# Caf\xE9\xFF\n02000000:01\n").ends_with("=02000000:01;0"));
}

TEST(GbaCheats, aLibretroFile)
{
    CHECK(Read("cheats = 3\n\ncheat0_desc = \"Infinite Money\"\ncheat0_code = \"02000000:FF+02000001:FF\"\ncheat0_enable = true\n\n"
        "cheat1_desc = 'Single \\\"quoted\\\"'\ncheat1_code = \"12345678 9ABCDEF0\"\ncheat1_enable = false\n\ncheat2_desc = \"Bad\"\ncheat2_code = \"XYZ\"\n")
        == "Infinite Money=02000000:FF 02000001:FF;Single \"quoted\"=12345678 9ABCDEF0;1");
    CHECK(Read("cheats = 1\ncheat1_code = \"02000000:01\"\n") == "unsupported");
    CHECK(Read("cheats = 1\nsomething else\n") == "unsupported" && Read("cheats = 1\ncheats = 1\n") == "unsupported");
    CHECK(Read("cheats = 0\n") == "empty");
}

TEST(GbaCheats, filesThatAreNone)
{
    CHECK(Read("") == "empty" && Read("\n\r\n  \n!disabled\n") == "empty");
    CHECK(Read("[Infinite Money]\nON=1234,FF;\n[GameInfo]\nName=Test\n") == "unsupported");
    CHECK(Read("hello world\n") == "unsupported" && Read("#\nhello world\n") == "unsupported");
    CHECK(Read(std::string(GBA_CHEAT_FILE_BYTES + 1, 'a')) == "too large" && Read("# A\n" + std::string(8193, '0')) == "too large");
    std::string many;
    for (int i = 0; i < 1001; i++)
        many += "# A\n02000000:01\n";
    CHECK(Read(many) == "too large" && Read("cheats = 1001\n") == "too large" && Read("cheats = 99999999999999999999\n") == "too large");
}

TEST(GbaCheats, aFileIsAFolderOfItsOwnAllOff)
{
    Folder folder;
    CheatDb db;
    CHECK(db.Open(folder.Dir / "cheats.db"));
    fs::path file = folder.Write("Emerald codes.cheats", "# Walk\n02000000:01\n# Bad\n1\n");
    GbaCheatImport result = ImportGbaCheatFile(db, file, GBA_ROM);
    CHECK(result.Outcome == GbaCheatImport::Kind::Done && result.Cheats == 1 && result.Skipped == 1);
    std::vector<CheatFolder> folders = db.Folders(db.FindGame(GBA_ROM));
    CHECK(folders.size() == 1 && folders[0].Name == "Emerald codes");
    std::vector<Cheat> cheats = db.CheatsIn(folders[0].Id);
    CHECK(cheats.size() == 1 && cheats[0].Code == "02000000:01" && !cheats[0].IsEnabled);
    CHECK(ImportGbaCheatFile(db, file, GBA_ROM).Outcome == GbaCheatImport::Kind::FolderExists);
    CHECK(db.CheatsIn(folders[0].Id).size() == 1);
    // the player's own: the imported database goes without them
    CHECK(db.DeleteImported().has_value() && db.CheatsIn(folders[0].Id).size() == 1);
    CHECK(ImportGbaCheatFile(db, folder.Dir / "none.cht", GBA_ROM).Outcome == GbaCheatImport::Kind::ReadFailed);
}

TEST(GbaCheats, noCheatReachesAGameOfTheOtherSystem)
{
    Folder folder;
    CheatDb db;
    CHECK(db.Open(folder.Dir / "cheats.db"));
    CheatRom ds = GBA_ROM;
    ds.IsGba = false;
    CHECK(db.AddFolder(GBA_ROM, ParsedFolder {"Mine", {ParsedCheat {"Walk", "", "02000000:01"}}}));
    int64_t cheat = db.CheatsIn(db.Folders(db.FindGame(GBA_ROM))[0].Id)[0].Id;
    CHECK(db.SetEnabled(cheat, true));
    auto own = db.EnabledCodes(GBA_ROM), others = db.EnabledCodes(ds);
    CHECK(own && own->size() == 1 && others && others->empty() && db.FindGame(ds) == 0);
    // a DS game of the same code and checksum gets none, and an imported one is left out, not the whole file
    CHECK(!db.AddFolder(ds, "Theirs"));
    ParsedGame theirs = {ds, {ParsedFolder {"Theirs", {ParsedCheat {"Lives", "", "02000000 00000001"}}}}};
    CHECK(db.BeginImport() && db.ImportGame(theirs) && db.CommitImport("test"));
    CHECK(db.Folders(db.FindGame(GBA_ROM)).size() == 1 && db.Games().size() == 1 && db.Games()[0].IsGba);

    CheatRom other = {"DS game", "ASME", "1234ABCD"};
    CHECK(db.AddFolder(other, "DS") && db.Games().size() == 2);
    other.IsGba = true;
    CHECK(db.FindGame(other) == 0 && !db.AddFolder(other, "GBA"));
}

TEST(GbaCheats, aDatabaseOfTheLastVersionKeepsItsCheats)
{
    Folder folder;
    CheatRom ds = {"DS game", "ASME", "1234ABCD"};
    {
        CheatDb db;
        CHECK(db.Open(folder.Dir / "cheats.db") && db.AddFolder(ds, "Mine"));
    }
    sqlite3* raw = nullptr;
    CHECK(sqlite3_open((folder.Dir / "cheats.db").string().c_str(), &raw) == SQLITE_OK);
    CHECK(sqlite3_exec(raw, "DROP TABLE gba_game; PRAGMA user_version = 1", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(raw);
    CheatDb db;
    CHECK(db.Open(folder.Dir / "cheats.db"));
    CHECK(db.Folders(db.FindGame(ds)).size() == 1 && db.AddFolder(GBA_ROM, "GBA") && db.Games().size() == 2);
}

}
