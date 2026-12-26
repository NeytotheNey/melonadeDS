// ROM reads that fail or are cancelled partway, and the rows an older build stored from them
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#else
#include <winsock2.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Library.h"
#include "MetadataSync.h"
#include "RomFile.h"
#include "Settings.h"
#include "Test.h"
#include "miniz/miniz.h"
#include "sqlite/sqlite3.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

constexpr uint32_t ARM7_AT = 0x1000, ARM9_AT = 0x4000, CODE_SIZE = 0x1000;
constexpr const char* WRONG_HASH = "0123456789abcdef0123456789abcdef";

void Put(std::string& out, size_t at, uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
        out[at + i] = (char)(value >> (i * 8));
}

void Append(std::string& out, uint64_t value, int bytes)
{
    out.resize(out.size() + bytes);
    Put(out, out.size() - bytes, value, bytes);
}

// a ROM with a titled banner, whose code is [fill] and whose ARM9 code ends it
std::string MakeRom(char fill, uint32_t arm9At = ARM9_AT)
{
    std::string rom(arm9At + CODE_SIZE, '\0');
    memcpy(&rom[0], "TEST GAME", 9);
    memcpy(&rom[0x0C], "ATSE", 4);
    Put(rom, 0x20, arm9At, 4);
    Put(rom, 0x2C, CODE_SIZE, 4);
    Put(rom, 0x30, ARM7_AT, 4);
    Put(rom, 0x3C, CODE_SIZE, 4);
    Put(rom, 0x68, ARM7_AT + CODE_SIZE, 4);
    std::fill_n(rom.begin() + ARM7_AT, CODE_SIZE, fill);
    std::fill_n(rom.begin() + arm9At, CODE_SIZE, fill);
    size_t banner = ARM7_AT + CODE_SIZE;
    rom[banner] = 1;
    const std::string title = "Test Game";
    for (size_t i = 0; i < title.size(); i++)
        rom[banner + 0x340 + i * 2] = title[i];
    return rom;
}

// a GBA ROM of zeros after its header, with the title and code MakeRom gives
std::string MakeGba(size_t size = 0x5000)
{
    std::string rom(size, '\0');
    rom[0x03] = (char)0xEA;
    memcpy(&rom[0xA0], "TEST GAME", 9);
    memcpy(&rom[0xAC], "ATSE", 4);
    rom[0xB2] = (char)0x96;
    return rom;
}
// MakeGba's MD5 sums, from Python's hashlib
constexpr const char* GBA_HASH = "86d931b2ec19a9e718ad91774227210c";
constexpr const char* GBA_HASH_512 = "7e44420043697ce6f36d43a41bedee6f";
constexpr const char* GBA_HASH_32M = "a8454c626eea4d579a1b00e552d3d285";

// "g.gba", MakeGba(512), made by 7-Zip 26
const std::string SEVEN_ZIP_WITH_GBA(
    "\x37\x7a\xbc\xaf\x27\x1c\x00\x04\x1f\x82\xbd\xc4\x29\x00\x00\x00\x00\x00\x00\x00\x52\x00\x00\x00\x00\x00\x00\x00\xff\x0b\x5e\x49"
    "\xe0\x01\xff\x00\x21\x5d\x00\x00\x68\x38\xdf\x31\xc6\x00\xa3\x09\x07\xc6\x50\x66\x1c\x7d\x5a\x2c\x61\xf0\xe1\x1c\x22\xbd\xf4\x34"
    "\x7a\xa2\x6c\x24\x71\xc6\x9f\x00\x00\x01\x04\x06\x00\x01\x09\x29\x00\x07\x0b\x01\x00\x01\x21\x21\x01\x00\x0c\x82\x00\x00\x08\x0a"
    "\x01\x47\x1b\xac\x42\x00\x00\x05\x01\x19\x0b\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x11\x0d\x00\x67\x00\x2e\x00\x67\x00\x62"
    "\x00\x61\x00\x00\x00\x14\x0a\x01\x00\xc1\x1a\x32\x20\xe1\x94\xdd\x01\x15\x06\x01\x00\x20\x80\xa4\x81\x00\x00", 155);

// a zip of [rom] in deflate's stored blocks, the one at [damagedAt] of a type that doesn't exist, so the size is the same either way
std::string MakeZip(const std::string& rom, size_t damagedAt = std::string::npos, const std::string& name = "game.nds")
{
    constexpr size_t BLOCK = 0x2000;
    std::string data;
    for (size_t at = 0; at < rom.size(); at += BLOCK)
    {
        size_t size = std::min(BLOCK, rom.size() - at);
        bool damaged = damagedAt >= at && damagedAt < at + size;
        data += (char)((at + size == rom.size() ? 1 : 0) | (damaged ? 6 : 0));
        Append(data, size, 2);
        Append(data, ~size & 0xFFFF, 2);
        data.append(rom, at, size);
    }
    std::string common;
    Append(common, 20, 2);
    Append(common, 0, 2);
    Append(common, 8, 2);
    Append(common, 0, 4);
    Append(common, mz_crc32(MZ_CRC32_INIT, (const uint8_t*)rom.data(), rom.size()), 4);
    Append(common, data.size(), 4);
    Append(common, rom.size(), 4);
    Append(common, name.size(), 2);
    Append(common, 0, 2);
    std::string zip = "PK\x03\x04" + common + name + data;
    std::string directory = std::string("PK\x01\x02") + std::string("\x14\x00", 2) + common + std::string(14, '\0') + name;
    size_t directoryAt = zip.size();
    zip += directory + "PK\x05\x06" + std::string(4, '\0');
    Append(zip, 1, 2);
    Append(zip, 1, 2);
    Append(zip, directory.size(), 4);
    Append(zip, directoryAt, 4);
    Append(zip, 0, 2);
    return zip;
}

// [text] written to [file], with the last write time it had
void Rewrite(const fs::path& file, const std::string& text)
{
    std::error_code error;
    bool existed = fs::exists(file, error);
    fs::file_time_type time = existed ? fs::last_write_time(file, error) : fs::file_time_type();
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    // (a new file's too, as libstdc++ reads whole seconds on Windows)
    fs::last_write_time(file, existed ? time : fs::last_write_time(file, error), error);
}

// a profile and a ROM folder of their own, removed at the end
class Folders
{
public:
    explicit Folders(const char* name) : Root(fs::temp_directory_path() / (std::string("melonade-tests-") + name))
    {
        std::error_code error;
        fs::remove_all(Root, error);
        fs::create_directories(Root / "profile", error);
        fs::create_directories(Root / "roms", error);
    }
    ~Folders()
    {
        std::error_code error;
        fs::remove_all(Root, error);
    }
    Folders(const Folders&) = delete;

    void Open(Library& library) const
    {
        library.SetFolders({PathToUtf8(Root / "roms"), PathToUtf8(Root / "share")}, false);
        library.Open(Root / "profile", 1);
    }
    // the list after a scan, with [before] and [after] run around it
    std::vector<LibraryEntry> Scan(const std::function<void(Library&)>& before = {}, const std::function<void(Library&)>& after = {}) const
    {
        Library library;
        Open(library);
        if (before)
            before(library);
        library.Rescan();
        for (int i = 0; i < 10000 && (!library.GetProgress().Scanned || library.Busy()); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (after)
            after(library);
        return *library.Entries();
    }
    bool Sql(const std::string& sql) const
    {
        sqlite3* db = nullptr;
        bool ok = sqlite3_open(PathToUtf8(Root / "profile" / "library.db").c_str(), &db) == SQLITE_OK
            && sqlite3_exec(db, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
        sqlite3_close(db);
        return ok;
    }
    // every row [sql] gives, a line for each
    std::vector<std::string> Rows(const std::string& sql) const
    {
        std::vector<std::string> rows;
        sqlite3* db = nullptr;
        auto add = [](void* out, int count, char** values, char**)
        {
            std::string row;
            for (int i = 0; i < count; i++)
                row += std::string(values[i] ? values[i] : "NULL") + "|";
            ((std::vector<std::string>*)out)->push_back(row);
            return 0;
        };
        if (sqlite3_open(PathToUtf8(Root / "profile" / "library.db").c_str(), &db) != SQLITE_OK
            || sqlite3_exec(db, sql.c_str(), add, &rows, nullptr) != SQLITE_OK)
            rows = {std::string("failed: ") + sqlite3_errmsg(db)};
        sqlite3_close(db);
        return rows;
    }
    // library.db as an older build left it, every row with a short read's hash and no title
    bool MakeOldRowsWrong() const
    {
        // (fails on a build without the columns, where there's nothing to undo)
        (void)Sql("PRAGMA user_version = 3; ALTER TABLE roms DROP COLUMN read_checked; ALTER TABLE play_history DROP COLUMN play_time; ALTER TABLE roms DROP COLUMN system");
        return Sql(std::string("UPDATE roms SET ra_hash = '") + WRONG_HASH + "', title = NULL, crc32 = '0000abcd'");
    }

    const fs::path Root;
};

// passes [Inner]'s reads on, calling [OnRead] with each one's number (from 1) before it; a read it refuses fails with nothing read
class WatchedData : public RomData
{
public:
    WatchedData(std::unique_ptr<RomData> inner, std::function<bool(int)> onRead) : Inner(std::move(inner)), OnRead(std::move(onRead)) {}
    size_t Read(uint64_t offset, void* out, size_t size) override
    {
        if (OnRead(++Reads))
            return Inner->Read(offset, out, size);
        Refused = true;
        return 0;
    }
    uint64_t Size() const override { return Inner->Size(); }
    bool Failed() const override { return Refused || Inner->Failed(); }
    int Reads = 0;

private:
    std::unique_ptr<RomData> Inner;
    std::function<bool(int)> OnRead;
    bool Refused = false;
};

std::string HashOf(const fs::path& file)
{
    std::unique_ptr<RomData> data = OpenRomFile(file);
    RomInfo info;
    return data && ReadRomInfo(*data, *SystemOfRomName(PathToUtf8(file)), 1, info) ? info.RaHash : std::string();
}

// the entry of the file [name], an empty one with the state -1 when it isn't listed
LibraryEntry EntryOf(const std::vector<LibraryEntry>& entries, const std::string& name)
{
    auto entry = std::find_if(entries.begin(), entries.end(), [&](const LibraryEntry& e) { return e.FileName == name; });
    if (entry != entries.end())
        return *entry;
    LibraryEntry none;
    none.State = -1;
    return none;
}

bool IsGbaGame(const LibraryEntry& e, const char* hash)
{
    return e.State == LibraryEntry::kRead && e.System == RomSystem::Gba && e.RaHash == hash && e.GameCode == "ATSE" && e.HeaderTitle == "TEST GAME"
        && e.Title.empty() && !e.Icon;
}

// what an app of version 5 writes for an archive without a DS ROM, whether it adds the row or updates it
constexpr const char* OLD_NOT_A_ROM = "state = 1, entry = '', rom_size = 0, game_code = NULL, region = NULL, header_title = NULL, title = NULL,"
    " title_language = 1, developer = NULL, dsiware = 0, ra_hash = NULL, icon = NULL, scanned_at = scanned_at + 1, read_checked = scanned_at + 1";

RomConfig Named(const char* name)
{
    RomConfig config;
    config.CustomName = name;
    return config;
}

}

TEST(LibraryRead, aFailedReadOfAPlainFileGivesNoRomInfo)
{
    Folders folders("read-plain");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    RomInfo info;
    WatchedData whole(OpenRomFile(file), [](int) { return true; });
    CHECK(ReadRomInfo(whole, RomSystem::Ds, 1, info));
    CHECK(info.Title == "Test Game");
    CHECK(info.RaHash.size() == 32);
    CHECK(whole.Reads > 3);
    for (int failing = 1; failing <= whole.Reads; failing++)
    {
        WatchedData data(OpenRomFile(file), [&](int read) { return read != failing; });
        CHECK(!ReadRomInfo(data, RomSystem::Ds, 1, info));
        CHECK(data.Failed());
    }
    // cut off behind the opened file's back, past its header
    std::unique_ptr<RomData> data = OpenRomFile(file);
    fs::resize_file(file, ARM9_AT + 0x10);
    CHECK(!ReadRomInfo(*data, RomSystem::Ds, 1, info));
    CHECK(data->Failed());
}

TEST(LibraryRead, aCancelledReadOfAZipGivesNoRomInfo)
{
    Folders folders("read-zip");
    fs::path file = folders.Root / "roms" / "a.zip";
    Rewrite(file, MakeZip(MakeRom('a')));
    ArchiveEntry entry;
    std::string error;
    CHECK(FindRomInArchive(file, entry, error));
    RomInfo info;
    // (the last reads are of parts already unpacked, which a cancel leaves readable)
    for (int at = 1; at <= 3; at++)
    {
        std::atomic<bool> cancel = false;
        WatchedData data(OpenArchiveRom(file, entry, &cancel), [&](int read) { cancel = read >= at; return true; });
        CHECK(!ReadRomInfo(data, RomSystem::Ds, 1, info));
        CHECK(data.Failed());
    }
}

#ifndef _WIN32
TEST(LibraryRead, aFullDiskIsTheReasonAnUnpackingGives)
{
    Folders folders("full-disk");
    fs::path file = folders.Root / "roms" / "a.zip", dest = folders.Root / "a.nds";
    Rewrite(file, MakeZip(MakeRom('a')));
    ArchiveEntry entry;
    std::string error;
    CHECK(FindRomInArchive(file, entry, error));
    // the file it writes first, on the device that is always full
    fs::create_symlink("/dev/full", folders.Root / "a.nds.tmp");
    CHECK(!ExtractArchiveRom(file, entry, dest, error));
    CHECK(error.rfind("can't write ", 0) == 0);
    CHECK(!fs::exists(dest));
    error.clear();
    CHECK(ExtractArchiveRom(file, entry, dest, error) && error.empty());
    CHECK(fs::file_size(dest) == entry.Size);
}
#endif

// a read error partway: listed without a hash, then read again though the file didn't change, with what was set for it meanwhile
TEST(LibraryRead, aDamagedZipIsReadAgainWithItsSettings)
{
    Folders folders("damaged-zip");
    fs::path file = folders.Root / "roms" / "a.zip";
    Rewrite(file, MakeZip(MakeRom('a'), ARM9_AT));
    std::vector<LibraryEntry> failed = folders.Scan({}, [&](Library& library)
    {
        library.SetConfig(Library::ConfigKey("", PathToUtf8(file)), Named("Mine"));
    });
    CHECK(failed.size() == 1);
    CHECK(failed[0].State == LibraryEntry::kFailed);
    CHECK(failed[0].RaHash.empty());
    Rewrite(file, MakeZip(MakeRom('a')));
    std::vector<LibraryEntry> read = folders.Scan();
    Rewrite(folders.Root / "a.nds", MakeRom('a'));
    CHECK(read.size() == 1);
    CHECK(read[0].State == LibraryEntry::kRead);
    CHECK(read[0].Id == failed[0].Id);
    CHECK(read[0].RaHash == HashOf(folders.Root / "a.nds"));
    CHECK(read[0].Config == Named("Mine"));
}

TEST(LibraryRead, aQuitDuringAZipStoresNothingWrong)
{
    Folders folders("quit-zip");
    std::string rom = MakeRom('a', 32 << 20);
    Rewrite(folders.Root / "a.nds", rom);
    Rewrite(folders.Root / "roms" / "a.zip", MakeZip(rom));
    std::string right = HashOf(folders.Root / "a.nds");
    for (int run = 0; run < 3; run++)
    {
        {
            Library library;
            folders.Open(library);
            library.Rescan();
            for (int i = 0; i < 10000 && library.GetProgress().Current.empty(); i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            library.Close();
        }
        LibraryDb db;
        std::vector<LibraryEntry> rows;
        CHECK(db.Open(folders.Root / "profile" / "library.db"));
        CHECK(db.LoadRoms(rows));
        // (one the quit came too late for is whole)
        CHECK(rows.empty() || (rows[0].State == LibraryEntry::kRead && rows[0].RaHash == right && rows[0].Title == "Test Game"));
    }
}

#ifndef _WIN32
TEST(LibraryRead, anArchiveThatDoesntOpenIsReadAgain)
{
    // (root opens it whatever its permissions)
    if (geteuid() == 0)
        return;
    Folders folders("locked-zip");
    fs::path file = folders.Root / "roms" / "a.zip";
    Rewrite(file, MakeZip(MakeRom('a')));
    fs::permissions(file, fs::perms::none);
    std::vector<LibraryEntry> locked = folders.Scan();
    fs::permissions(file, fs::perms::owner_all);
    std::vector<LibraryEntry> read = folders.Scan();
    CHECK(locked.size() == 1);
    CHECK(locked[0].State == LibraryEntry::kFailed);
    CHECK(read.size() == 1);
    CHECK(read[0].State == LibraryEntry::kRead);
}
#endif

TEST(LibraryRead, anOlderBuildsWrongRowIsReadAgainOnce)
{
    Folders folders("heal");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    std::string right = HashOf(file);
    std::vector<LibraryEntry> first = folders.Scan({}, [&](Library& library)
    {
        library.SetConfig(WRONG_HASH, Named("Mine"));
        library.MarkPlayed(PathToUtf8(file));
    });
    CHECK(first.size() == 1);
    CHECK(folders.MakeOldRowsWrong());
    RomConfig held;
    std::vector<LibraryEntry> before;
    std::vector<LibraryEntry> healed = folders.Scan([&](Library& library) { before = *library.Entries(); }, [&](Library& library)
    {
        // a menu open since before the scan still has the old key
        held = library.GetConfig(WRONG_HASH);
        library.SetConfig(WRONG_HASH, Named("Changed"));
    });
    CHECK(before.size() == 1);
    CHECK(before[0].RaHash == WRONG_HASH);
    CHECK(before[0].Config == Named("Mine"));
    CHECK(held == Named("Mine"));
    CHECK(healed.size() == 1);
    CHECK(healed[0].RaHash == right);
    CHECK(healed[0].Title == "Test Game");
    CHECK(healed[0].Id == first[0].Id);
    CHECK(healed[0].LastPlayed == first[0].LastPlayed);
    CHECK(healed[0].LastPlayed > 0);
    CHECK(healed[0].Config == Named("Changed"));
    // the whole ROM's hashes stay, and the next scan doesn't read it again
    std::vector<LibraryDb::RomHashRow> hashes;
    {
        LibraryDb db;
        CHECK(db.Open(folders.Root / "profile" / "library.db"));
        CHECK(db.LoadRomHashes(hashes));
    }
    CHECK(hashes.size() == 1);
    CHECK(hashes[0].Crc32 == "0000abcd");
    std::vector<LibraryEntry> next = folders.Scan();
    CHECK(next.size() == 1);
    CHECK(next[0].ScannedAt == healed[0].ScannedAt);
    CHECK(next[0].Config == Named("Changed"));
}

TEST(LibraryRead, anOlderBuildsRowStaysWhileItsFileCantBeRead)
{
    Folders folders("heal-later");
    fs::path file = folders.Root / "roms" / "a.zip";
    Rewrite(file, MakeZip(MakeRom('a')));
    std::vector<LibraryEntry> first = folders.Scan({}, [](Library& library) { library.SetConfig(WRONG_HASH, Named("Mine")); });
    CHECK(first.size() == 1);
    CHECK(folders.MakeOldRowsWrong());
    Rewrite(file, MakeZip(MakeRom('a'), ARM9_AT));
    std::vector<LibraryEntry> kept = folders.Scan();
    CHECK(kept.size() == 1);
    CHECK(kept[0].State == LibraryEntry::kRead);
    CHECK(kept[0].RaHash == WRONG_HASH);
    CHECK(kept[0].Config == Named("Mine"));
    Rewrite(file, MakeZip(MakeRom('a')));
    std::vector<LibraryEntry> healed = folders.Scan();
    CHECK(healed.size() == 1);
    CHECK(healed[0].RaHash == first[0].RaHash);
    CHECK(healed[0].Config == Named("Mine"));
}

TEST(LibraryRead, movedSettingsLeaveTheRightKeysOwn)
{
    Folders folders("heal-own-settings");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    std::string right = HashOf(file);
    folders.Scan({}, [&](Library& library)
    {
        library.SetConfig(WRONG_HASH, Named("Old"));
        library.SetConfig(right, Named("Own"));
    });
    CHECK(folders.MakeOldRowsWrong());
    std::vector<LibraryEntry> healed = folders.Scan();
    RomConfig old;
    folders.Scan({}, [&](Library& library) { old = library.GetConfig(WRONG_HASH); });
    CHECK(healed.size() == 1);
    CHECK(healed[0].RaHash == right);
    CHECK(healed[0].Config == Named("Own"));
    CHECK(old == Named("Old"));
}

// a menu open on a row without settings while its key changes, from a wrong hash or a failed read's path
TEST(LibraryRead, settingsMadeWithAnOldKeyAreTheGames)
{
    Folders folders("heal-menu");
    fs::path rom = folders.Root / "roms" / "a.nds", zip = folders.Root / "roms" / "b.zip";
    Rewrite(rom, MakeRom('a'));
    Rewrite(zip, MakeZip(MakeRom('b'), ARM9_AT));
    CHECK(folders.Scan().size() == 2);
    CHECK(folders.MakeOldRowsWrong());
    CHECK(folders.Sql("UPDATE roms SET ra_hash = NULL WHERE state = 3"));
    Rewrite(zip, MakeZip(MakeRom('b')));
    folders.Scan({}, [&](Library& library)
    {
        library.SetConfig(WRONG_HASH, Named("Mine"));
        library.SetConfig(Library::ConfigKey("", PathToUtf8(zip)), Named("Mine"));
    });
    std::vector<LibraryEntry> next = folders.Scan();
    CHECK(next.size() == 2);
    for (const LibraryEntry& e : next)
    {
        CHECK(e.State == LibraryEntry::kRead);
        CHECK(e.Config == Named("Mine"));
    }
}

// an older build that reads a changed file again in a library this build has checked
TEST(LibraryRead, aRowAnOlderBuildStoredOverACheckedOneIsReadAgain)
{
    Folders folders("heal-between");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    CHECK(folders.Scan().size() == 1);
    CHECK(folders.Sql(std::string("UPDATE roms SET scanned_at = scanned_at + 1, ra_hash = '") + WRONG_HASH + "'"));
    std::vector<LibraryEntry> healed = folders.Scan();
    CHECK(healed.size() == 1);
    CHECK(healed[0].RaHash == HashOf(file));
}

// two games with one wrong hash, one of them in a folder that isn't there: each gets the settings when it's read again
TEST(LibraryRead, anOfflineFoldersRowsAreReadAgainWhenItsBack)
{
    Folders folders("heal-offline");
    fs::path share = folders.Root / "share", away = folders.Root / "away";
    fs::create_directories(share);
    Rewrite(folders.Root / "roms" / "a.nds", MakeRom('a'));
    Rewrite(share / "b.nds", MakeRom('b'));
    std::string hashA = HashOf(folders.Root / "roms" / "a.nds"), hashB = HashOf(share / "b.nds");
    CHECK(hashA != hashB);
    CHECK(folders.Scan({}, [](Library& library) { library.SetConfig(WRONG_HASH, Named("Mine")); }).size() == 2);
    CHECK(folders.MakeOldRowsWrong());
    auto hashOf = [](const std::vector<LibraryEntry>& entries, const char* name)
    {
        auto entry = std::find_if(entries.begin(), entries.end(), [&](const LibraryEntry& e) { return e.FileName == name; });
        return entry != entries.end() && entry->Config == Named("Mine") ? entry->RaHash : std::string();
    };
    fs::rename(share, away);
    std::vector<LibraryEntry> offline = folders.Scan();
    CHECK(offline.size() == 2);
    CHECK(hashOf(offline, "a.nds") == hashA);
    CHECK(hashOf(offline, "b.nds") == WRONG_HASH);
    fs::rename(away, share);
    std::vector<LibraryEntry> back = folders.Scan();
    CHECK(back.size() == 2);
    CHECK(hashOf(back, "a.nds") == hashA);
    CHECK(hashOf(back, "b.nds") == hashB);
}

// a game started from the command line, which doesn't scan
TEST(LibraryRead, aGameBootedFromAnOlderBuildsRowGetsItsRightHash)
{
    Folders folders("heal-boot");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    std::string right = HashOf(file);
    folders.Scan({}, [](Library& library) { library.SetConfig(WRONG_HASH, Named("Mine")); });
    CHECK(folders.MakeOldRowsWrong());
    Library library;
    folders.Open(library);
    Library::Identity unread = library.IdentityFor(PathToUtf8(file), PathToUtf8(folders.Root / "missing.nds"));
    CHECK(!unread.Read);
    CHECK(unread.RaHash == WRONG_HASH);
    Library::Identity identity = library.IdentityFor(PathToUtf8(file), PathToUtf8(file));
    CHECK(identity.Read);
    CHECK(identity.RaHash == right);
    CHECK(library.GetConfig(right) == Named("Mine"));
}

TEST(LibraryRead, aGameBootedInAnotherOnesPlaceLeavesItsSettings)
{
    Folders folders("heal-replaced");
    fs::path file = folders.Root / "roms" / "a.nds";
    Rewrite(file, MakeRom('a'));
    folders.Scan({}, [](Library& library) { library.SetConfig(WRONG_HASH, Named("Mine")); });
    CHECK(folders.MakeOldRowsWrong());
    // the same size, written an hour later
    Rewrite(file, MakeRom('b'));
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::hours(1));
    std::string right = HashOf(file);
    Library library;
    folders.Open(library);
    CHECK(library.IdentityFor(PathToUtf8(file), PathToUtf8(file)).RaHash == right);
    CHECK(library.GetConfig(right) == RomConfig());
    CHECK(library.GetConfig(WRONG_HASH) == Named("Mine"));
}

#ifndef _WIN32
// /proc/self/mem is a regular file that can't be measured or read at its start
TEST(LibraryRead, anArchiveWhoseSeekOrReadFailsIsUnreadable)
{
    Folders folders("seek-zip");
    for (const char* name : {"a.zip", "a.7z"})
    {
        fs::path file = folders.Root / name;
        fs::create_symlink("/proc/self/mem", file);
        ArchiveEntry entry;
        std::string error;
        ArchiveProblem problem = ArchiveProblem::None;
        CHECK(!FindRomInArchive(file, entry, error, &problem));
        CHECK(problem == ArchiveProblem::ReadFailed);
    }
}
#endif

// ---------- GBA games

TEST(LibraryRead, aGbaRomNeedsAWholeAndRightHeader)
{
    Folders folders("gba-header");
    fs::path file = folders.Root / "a.gba";
    RomInfo info;
    bool hasFailed = false;
    auto isRead = [&](const std::string& rom)
    {
        Rewrite(file, rom);
        std::unique_ptr<RomData> data = OpenRomFile(file);
        bool isRom = ReadRomInfo(*data, RomSystem::Gba, 1, info);
        hasFailed |= data->Failed();
        return isRom;
    };
    CHECK(isRead(MakeGba()));
    CHECK(info.RaHash == GBA_HASH);
    CHECK(info.GameCode == "ATSE");
    CHECK(info.HeaderTitle == "TEST GAME");
    CHECK(info.Title.empty() && info.Icon.empty() && !info.DsiWare);
    CHECK(isRead(MakeGba(0xC0)));
    CHECK(!isRead(MakeGba().substr(0, 0xBF)));
    CHECK(!isRead(""));
    for (size_t at : {0x03, 0xB2})
    {
        std::string rom = MakeGba();
        rom[at] = 0;
        CHECK(!isRead(rom));
    }
    CHECK(!isRead(MakeRom('a')));
    CHECK(!hasFailed);
}

TEST(LibraryRead, aGbaRomAbove32MiBHasNoHash)
{
    Folders folders("gba-size");
    fs::path file = folders.Root / "a.gba";
    Rewrite(file, MakeGba());
    fs::resize_file(file, 32 << 20);
    CHECK(HashOf(file) == GBA_HASH_32M);
    fs::resize_file(file, (32 << 20) + 1);
    std::unique_ptr<RomData> data = OpenRomFile(file);
    RomInfo info;
    CHECK(ReadRomInfo(*data, RomSystem::Gba, 1, info));
    CHECK(info.RaHash.empty());
}

TEST(LibraryRead, aFailedReadOfAGbaRomGivesNoRomInfo)
{
    Folders folders("gba-failed");
    fs::path file = folders.Root / "a.gba";
    Rewrite(file, MakeGba(0x30000));
    RomInfo info;
    WatchedData whole(OpenRomFile(file), [](int) { return true; });
    CHECK(ReadRomInfo(whole, RomSystem::Gba, 1, info));
    CHECK(whole.Reads > 2);
    for (int failing = 1; failing <= whole.Reads; failing++)
    {
        WatchedData data(OpenRomFile(file), [&](int read) { return read != failing; });
        CHECK(!ReadRomInfo(data, RomSystem::Gba, 1, info));
        CHECK(data.Failed());
    }
}

TEST(LibraryRead, gbaGamesAreListedByTheirFileNameAndReadOnce)
{
    Folders folders("gba-list");
    fs::path roms = folders.Root / "roms";
    Rewrite(roms / "Plain.gba", MakeGba());
    Rewrite(roms / "Zip.zip", MakeZip(MakeGba(), std::string::npos, "game.gba"));
    Rewrite(roms / "Seven.7z", SEVEN_ZIP_WITH_GBA);
    Rewrite(roms / "Wrong.gba", "not a ROM");
    Rewrite(roms / "Damaged.zip", MakeZip(MakeGba(), 0x4000, "game.gba"));
    std::vector<LibraryEntry> first = folders.Scan();
    CHECK(first.size() == 4);
    CHECK(IsGbaGame(EntryOf(first, "Plain.gba"), GBA_HASH));
    CHECK(EntryOf(first, "Plain.gba").Name() == "Plain");
    CHECK(IsGbaGame(EntryOf(first, "Zip.zip"), GBA_HASH));
    CHECK(EntryOf(first, "Zip.zip").Entry == "game.gba");
    CHECK(EntryOf(first, "Zip.zip").Name() == "Zip");
    CHECK(IsGbaGame(EntryOf(first, "Seven.7z"), GBA_HASH_512));
    LibraryEntry damaged = EntryOf(first, "Damaged.zip");
    CHECK(damaged.State == LibraryEntry::kFailed && damaged.System == RomSystem::Gba && damaged.RaHash.empty());
    std::vector<LibraryEntry> stored, next = folders.Scan([&](Library& library) { stored = *library.Entries(); });
    CHECK(stored.size() == 4 && next.size() == 4);
    for (const LibraryEntry& e : first)
    {
        LibraryEntry s = EntryOf(stored, e.FileName), n = EntryOf(next, e.FileName);
        CHECK(s.State == e.State && s.System == e.System && s.RaHash == e.RaHash && s.Id == e.Id);
        CHECK(e.State == LibraryEntry::kFailed || n.ScannedAt == e.ScannedAt);
    }
}

TEST(LibraryRead, anOnlineOnlyGbaFileKeepsItsSystem)
{
    Folders folders("gba-online");
    LibraryDb db;
    CHECK(db.Open(folders.Root / "profile" / "library.db"));
    LibraryEntry e;
    e.Path = PathToUtf8(folders.Root / "roms" / "a.gba");
    e.State = LibraryEntry::kNotRead;
    e.System = RomSystem::Gba;
    CHECK(db.StoreRom(e));
    std::vector<LibraryEntry> rows;
    CHECK(db.LoadRoms(rows));
    CHECK(rows.size() == 1 && rows[0].State == LibraryEntry::kNotRead && rows[0].System == RomSystem::Gba);
}

TEST(LibraryRead, aVersion5LibraryKeepsItsRowsAndFindsItsGbaZip)
{
    Folders folders("gba-migration");
    fs::path roms = folders.Root / "roms";
    Rewrite(roms / "a.nds", MakeRom('a'));
    Rewrite(roms / "b.zip", MakeZip(MakeRom('b')));
    Rewrite(roms / "gba.zip", MakeZip(MakeGba(), std::string::npos, "game.gba"));
    Rewrite(roms / "none.zip", MakeZip("text", std::string::npos, "readme.x"));
    std::vector<LibraryEntry> first = folders.Scan({}, [&](Library& library)
    {
        library.SetConfig(HashOf(roms / "a.nds"), Named("Mine"));
        library.MarkPlayed(PathToUtf8(roms / "a.nds"));
        (void)library.Database().AddPlayTime(PathToUtf8(roms / "a.nds"), 1234);
    });
    CHECK(first.size() == 3);
    // the version 5 app's own row for the two zips, and the tables of the metadata sync
    CHECK(folders.Sql(std::string("UPDATE roms SET ") + OLD_NOT_A_ROM + " WHERE path LIKE '%gba.zip' OR path LIKE '%none.zip';"
        "UPDATE roms SET crc32 = '0000abcd', md5 = 'm', sha1 = 's' WHERE path LIKE '%a.nds';"
        "INSERT INTO ra_hash_library VALUES ('00112233445566778899aabbccddeeff', 7, 18);"
        "INSERT INTO ra_game_metadata (game_id, title, fetched_at, fetch_status) VALUES (7, 'Seven', 5, 0);"
        "INSERT INTO libretro_art VALUES ('Name', 'box', 6);"
        "INSERT INTO sync_state VALUES ('last_sync', '99');"
        "ALTER TABLE roms DROP COLUMN system; PRAGMA user_version = 5"));
    std::vector<std::string> tables {"play_history", "rom_config", "ra_hash_library", "ra_game_metadata", "libretro_art", "sync_state"};
    auto dump = [&]
    {
        std::vector<std::string> rows;
        for (const std::string& table : tables)
        {
            std::vector<std::string> found = folders.Rows("SELECT '" + table + "', * FROM " + table + " ORDER BY 2, 3");
            rows.insert(rows.end(), found.begin(), found.end());
        }
        return rows;
    };
    std::string oldColumns = "SELECT id, path, entry, file_size, file_time, state, rom_size, game_code, region, header_title, title, title_language,"
        " developer, dsiware, ra_hash, crc32, md5, sha1, hex(icon), scanned_at, read_checked FROM roms ORDER BY id";
    CHECK(folders.Rows("SELECT * FROM roms LIMIT 1") == folders.Rows("SELECT id, path, entry, file_size, file_time, state, rom_size, game_code, region,"
        " header_title, title, title_language, developer, dsiware, ra_hash, crc32, md5, sha1, icon, scanned_at, read_checked FROM roms LIMIT 1"));
    std::vector<std::string> before = dump(), romsBefore = folders.Rows(oldColumns);
    CHECK(romsBefore.size() == 4);
    // a row in each table
    CHECK(before.size() == tables.size());
    {
        LibraryDb db;
        CHECK(db.Open(folders.Root / "profile" / "library.db"));
        CHECK(db.SchemaVersion() == 6);
    }
    CHECK(folders.Rows("PRAGMA user_version") == std::vector<std::string> {"6|"});
    CHECK(dump() == before);
    CHECK(folders.Rows(oldColumns) == romsBefore);
    CHECK(folders.Rows("SELECT count(*) FROM roms WHERE system IS NOT NULL") == std::vector<std::string> {"0|"});

    std::string dsRows = "SELECT * FROM roms WHERE state = 0 ORDER BY id", notRomRow = "SELECT * FROM roms WHERE path LIKE '%none.zip'";
    std::vector<std::string> dsBefore = folders.Rows(dsRows);
    CHECK(dsBefore.size() == 2);
    std::vector<LibraryEntry> opened, scanned = folders.Scan([&](Library& library) { opened = *library.Entries(); });
    CHECK(opened.size() == 2);
    CHECK(scanned.size() == 3);
    CHECK(IsGbaGame(EntryOf(scanned, "gba.zip"), GBA_HASH));
    CHECK(EntryOf(scanned, "gba.zip").Id == EntryOf(first, "gba.zip").Id);
    CHECK(EntryOf(scanned, "a.nds").Config == Named("Mine"));
    CHECK(EntryOf(scanned, "a.nds").PlayTime == 1234);
    // the DS rows weren't read again
    CHECK(folders.Rows(dsRows) == dsBefore);
    CHECK(dump() == before);
    // and then nothing is
    std::vector<std::string> all = folders.Rows("SELECT * FROM roms ORDER BY id");
    CHECK(folders.Scan().size() == 3);
    CHECK(folders.Rows("SELECT * FROM roms ORDER BY id") == all);
}

// an app of version 5 or older on this build's database, with its own SQL
TEST(LibraryRead, whatAnOlderAppStoresOverGbaRowsIsListedRight)
{
    Folders folders("gba-older-app");
    fs::path roms = folders.Root / "roms";
    std::string gba = MakeZip(MakeGba(), std::string::npos, "game.gba"), ds = MakeZip(MakeRom('a'));
    for (const char* name : {"added.zip", "now-ds.zip", "changed.zip", "now-gba.zip"})
        Rewrite(roms / name, gba);
    Rewrite(roms / "now-gba.zip", MakeZip(MakeGba(), std::string::npos, "game.txt"));
    CHECK(folders.Scan().size() == 3);
    // hidden from it, as it lists the state 0, 2 and 3
    CHECK(folders.Rows("SELECT DISTINCT state FROM roms") == std::vector<std::string> {"1|"});
    // the same size and time, so what it stores is what a scan finds
    CHECK(gba.size() == ds.size());
    Rewrite(roms / "now-ds.zip", ds);
    Rewrite(roms / "now-gba.zip", gba);
    CHECK(folders.Sql(std::string("CREATE TEMP TABLE old AS SELECT * FROM roms WHERE path LIKE '%added.zip';"
        "DELETE FROM roms WHERE path LIKE '%added.zip';"
        "INSERT INTO roms (path, entry, file_size, file_time, state, rom_size, title_language, dsiware, scanned_at, read_checked)"
        " SELECT path, '', file_size, file_time, 1, 0, 1, 0, scanned_at, scanned_at FROM old;"
        "UPDATE roms SET state = 0, entry = 'game.nds', rom_size = 20480, game_code = 'ATSE', header_title = 'TEST GAME', title = 'Test Game',"
        " title_language = 1, ra_hash = '") + WRONG_HASH + "', scanned_at = scanned_at + 1, read_checked = scanned_at + 1 WHERE path LIKE '%now-ds.zip';"
        "UPDATE roms SET " + OLD_NOT_A_ROM + " WHERE path LIKE '%changed.zip' OR path LIKE '%now-gba.zip'"));
    std::vector<LibraryEntry> opened, scanned = folders.Scan([&](Library& library) { opened = *library.Entries(); });
    // only the DS game until the scan has looked at the others
    CHECK(opened.size() == 1);
    CHECK(opened[0].FileName == "now-ds.zip");
    CHECK(scanned.size() == 4);
    LibraryEntry nowDs = EntryOf(scanned, "now-ds.zip");
    CHECK(nowDs.IsDsGame() && nowDs.Title == "Test Game");
    // (its hash shows that it wasn't read again)
    CHECK(nowDs.RaHash == WRONG_HASH);
    for (const char* name : {"added.zip", "changed.zip", "now-gba.zip"})
        CHECK(IsGbaGame(EntryOf(scanned, name), GBA_HASH));
}

TEST(LibraryRead, aRowOfTheOtherSystemIsNotTheBootedGame)
{
    Folders folders("gba-replaced");
    fs::path zip = folders.Root / "roms" / "a.zip", ds = folders.Root / "a.nds", gba = folders.Root / "a.gba";
    Rewrite(ds, MakeRom('a'));
    Rewrite(gba, MakeGba());
    std::string dsHash = HashOf(ds), path = PathToUtf8(zip);
    for (bool isGbaNow : {true, false})
    {
        Rewrite(zip, isGbaNow ? MakeZip(MakeRom('a')) : MakeZip(MakeGba(), std::string::npos, "game.gba"));
        // (a new time, so the scan reads it)
        fs::last_write_time(zip, fs::last_write_time(zip) + std::chrono::hours(1));
        const std::string old = isGbaNow ? dsHash : GBA_HASH, now = isGbaNow ? GBA_HASH : dsHash;
        folders.Scan({}, [&](Library& library)
        {
            CHECK(library.Entries()->size() == 1 && library.Entries()->at(0).RaHash == old);
            library.SetConfig(now, RomConfig());
            library.SetConfig(old, Named("Old"));
            // the archive's new ROM, unpacked for the start
            Library::Identity identity = library.IdentityFor(path, PathToUtf8(isGbaNow ? gba : ds));
            CHECK(identity.Read);
            CHECK(identity.RaHash == now);
            CHECK(library.GetConfig(Library::ConfigKey(identity.RaHash, path)) == RomConfig());
            CHECK(library.GetConfig(old) == Named("Old"));
            CHECK(library.IdentityFor(path, PathToUtf8(isGbaNow ? ds : gba)).RaHash == old);
        });
    }
}

// ---------- the metadata sync and GBA games

// a DAT's entry: a name, and the CRC32 or the serial when given
std::string DatGame(const std::string& name, const std::string& crc, const std::string& serial = "")
{
    return "game (\n\tname \"" + name + "\"\n" + (serial.empty() ? "" : "\tserial \"" + serial + "\"\n") + "\trom ( name \"" + name + ".rom\" size 1"
        + (crc.empty() ? "" : " crc " + crc) + " md5 0" + (serial.empty() ? "" : " serial \"" + serial + "\"") + " )\n)\n";
}

// [games] and as many others as a DAT needs to be taken for one
void WriteDat(const fs::path& profile, const std::string& system, std::string games)
{
    for (int i = 0; i < 100; i++)
        games += DatGame("Other " + std::to_string(i), "", "XXXX");
    fs::create_directories(profile / "libretro");
    Rewrite(profile / "libretro" / ("Nintendo - " + system + ".dat"), "clrmamepro (\n)\n" + games);
}

std::string CrcOf(const std::string& rom)
{
    char text[16];
    snprintf(text, sizeof(text), "%08x", (uint32_t)mz_crc32(MZ_CRC32_INIT, (const uint8_t*)rom.data(), rom.size()));
    return text;
}

// a sync of [library] to its end, by default without the network; the requests it made
std::string Sync(Library& library, bool isOffline = true, const std::string& key = "key", bool covers = true)
{
    MetadataSync::Config config;
    config.NoSync = isOffline;
    config.RaBase = config.MediaBase = config.ThumbnailsBase = config.DatUrl = config.GbaThumbnailsBase = config.GbaDatUrl = "http://127.0.0.1:9";
    config.ApiDelayMs = 0;
    MetadataSync metadata;
    metadata.Open(library, config, key, covers);
    metadata.Request();
    for (int i = 0; i < 10000 && metadata.Busy(); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return metadata.Busy() || !metadata.Close() ? "stuck" : metadata.RequestCounts();
}

TEST(LibraryRead, aGbaGameGetsItsMetadataAndKeepsIt)
{
    Folders folders("gba-metadata");
    fs::path profile = folders.Root / "profile";
    Rewrite(folders.Root / "roms" / "a.gba", MakeGba());
    CHECK(folders.Scan().size() == 1);
    CHECK(folders.Sql(std::string("INSERT INTO ra_hash_library VALUES ('") + GBA_HASH + "', 7, 5);"
        "INSERT INTO ra_game_metadata (game_id, title, image_box_art, fetched_at, fetch_status) VALUES (7, 'Seven', '/Images/000007.png', 5, 0)"));
    fs::create_directories(profile / "media" / "ra" / "7");
    Rewrite(profile / "media" / "ra" / "7" / "box.png", "image");
    std::vector<LibraryEntry> entries;
    folders.Scan({}, [&](Library& library) { CHECK(Sync(library) == "0"); entries = *library.Entries(); });
    std::vector<std::string> rows = folders.Rows("SELECT * FROM roms");
    // stored as before, so an older app still doesn't list it
    CHECK(folders.Rows("SELECT state, system, crc32 IS NOT NULL, md5 = ra_hash FROM roms") == std::vector<std::string> {"1|1|1|1|"});
    for (int run = 0; run < 2; run++)
    {
        LibraryEntry gba = EntryOf(entries, "a.gba");
        CHECK(IsGbaGame(gba, GBA_HASH) && gba.Name() == "Seven" && gba.Crc32 == CrcOf(MakeGba()));
        CHECK(gba.RaHashState == kRaHashMatched && gba.RaGameId == 7 && gba.ArtSource == kArtRetroAchievements);
        // a restart and a rescan
        folders.Scan({}, [&](Library& library) { CHECK(Sync(library) == "0"); entries = *library.Entries(); });
        CHECK(folders.Rows("SELECT * FROM roms") == rows);
    }
}

TEST(LibraryRead, theSystemsHashLibrariesStayApart)
{
    Folders folders("gba-hashes");
    Rewrite(folders.Root / "roms" / "a.gba", MakeGba());
    Rewrite(folders.Root / "roms" / "b.nds", MakeRom('b'));
    CHECK(folders.Scan().size() == 2);
    // the GBA game's hash as a DS game's: no match, and no GBA list to say so
    CHECK(folders.Sql(std::string("INSERT INTO ra_hash_library VALUES ('") + GBA_HASH + "', 7, 18)"));
    std::vector<LibraryEntry> entries;
    folders.Scan({}, [&](Library& library) { CHECK(Sync(library) == "0"); entries = *library.Entries(); });
    CHECK(EntryOf(entries, "a.gba").RaGameId == 0 && EntryOf(entries, "a.gba").RaHashState == kRaHashUnknown);
    CHECK(EntryOf(entries, "b.nds").RaHashState == kRaHashUnmatched);
}

TEST(LibraryRead, aDsAndAGbaGameOfOneNameAndCodeShareNoArt)
{
    Folders folders("gba-art");
    fs::path roms = folders.Root / "roms", profile = folders.Root / "profile", art = profile / "media" / "libretro";
    // the same game code in both
    Rewrite(roms / "a.gba", MakeGba());
    Rewrite(roms / "b.nds", MakeRom('b'));
    std::vector<LibraryEntry> list;
    auto read = [&] { folders.Scan({}, [&](Library& library) { (void)Sync(library); list = *library.Entries(); }); };

    // only one system's DAT: nothing for the other's game
    WriteDat(profile, "Nintendo DS", DatGame("Twin (USA)", "", "ATSE"));
    read();
    CHECK(EntryOf(list, "b.nds").LibretroName == "Twin (USA)" && EntryOf(list, "a.gba").LibretroName.empty());
    WriteDat(profile, "Game Boy Advance", DatGame("Twin (USA)", "", "ATSE"));
    fs::create_directories(art / "Twin (USA) ~ccea90ed");
    Rewrite(art / "Twin (USA) ~ccea90ed" / "box.png", "image");
    read();
    LibraryEntry ds = EntryOf(list, "b.nds"), gba = EntryOf(list, "a.gba");
    // the DS game's file is where older apps put it
    CHECK(ds.LibretroName == "Twin (USA)" && ds.ArtSource == kArtLibretro);
    CHECK(gba.LibretroName == "Twin (USA)" && gba.ArtFile.empty() && gba.ArtSource == kArtNone);
    fs::create_directories(art / "gba_Twin (USA) ~c9e8cee9");
    Rewrite(art / "gba_Twin (USA) ~c9e8cee9" / "title.png", "image");
    read();
    CHECK(EntryOf(list, "b.nds").ArtFile.Path == ds.ArtFile.Path);
    CHECK(EntryOf(list, "a.gba").ArtFile.Path == PathToUtf8((art / "gba_Twin (USA) ~c9e8cee9" / "title.png").make_preferred()));

    // a missing mark of one system says nothing about the other's image
    CHECK(folders.Sql("INSERT INTO libretro_art VALUES ('Twin (USA)', 'title', 5)"));
    std::string requests;
    fs::remove_all(art);
    folders.Scan({}, [&](Library& library) { requests = Sync(library, false, ""); });
    CHECK(requests == "6 (hashlibrary 3, libretro 3)");
    CHECK(folders.Sql("INSERT INTO libretro_art VALUES ('gba|Twin (USA)', 'title', 5), ('gba|Twin (USA)', 'box', 5)"));
    folders.Scan({}, [&](Library& library) { requests = Sync(library, false, ""); });
    CHECK(requests == "4 (hashlibrary 3, libretro 1)");
}

TEST(LibraryRead, aGbaGamesNameComesFromItsCrcThenItsFourLetterSerial)
{
    Folders folders("gba-dat");
    fs::path profile = folders.Root / "profile";
    Rewrite(folders.Root / "roms" / "a.gba", MakeGba());
    auto name = [&](const std::string& games)
    {
        WriteDat(profile, "Game Boy Advance", games);
        std::string found;
        folders.Scan({}, [&](Library& library) { (void)Sync(library); found = EntryOf(*library.Entries(), "a.gba").LibretroName; });
        return found;
    };
    std::string bySerial = DatGame("Serial (Europe)", "", "ATSE") + DatGame("Serial (USA) (Proto)", "", "ATSE") + DatGame("Serial (USA)", "", "ATSE");
    CHECK(name(bySerial) == "Serial (USA)");
    CHECK(name(bySerial + DatGame("Crc (Japan)", CrcOf(MakeGba()), "ATSJ")) == "Crc (Japan)");
    // (a kiosk disc's serial, as the DAT has one)
    CHECK(name(DatGame("Kiosk (USA)", "", "ATSE01")).empty());
}

TEST(LibraryRead, onlyTheListsOfTheLibrarysSystemsAreAskedFor)
{
    Folders folders("gba-lists");
    fs::path roms = folders.Root / "roms";
    std::string both, noKey, off;
    auto sync = [&]
    {
        folders.Scan({}, [&](Library& library)
        {
            both = Sync(library, false);
            noKey = Sync(library, false, "");
            off = Sync(library, false, "", false);
        });
    };
    Rewrite(roms / "a.gba", MakeGba());
    sync();
    CHECK(both == "2 (dat 1, hashlibrary 1)" && noKey == both);
    // without the player's yes, nothing for either system
    CHECK(off == "0");
    Rewrite(roms / "b.nds", MakeRom('b'));
    sync();
    // (the first DAT that doesn't come doesn't hold back the other)
    CHECK(both == "5 (dat 2, hashlibrary 3)" && noKey == both);
    CHECK(off == "0");
    fs::remove(roms / "a.gba");
    sync();
    CHECK(both == "3 (dat 1, hashlibrary 2)" && noKey == both);
    CHECK(off == "0");
}

// ---------- the player's answer about covers

TEST(LibraryRead, onlyAnAnswerCountsForCovers)
{
    using Values = std::vector<std::pair<const char*, bool>>;
    auto answer = [](const Values& stored)
    {
        Settings settings;
        for (const auto& [key, value] : stored)
            settings.Set(key, picojson::value(value), false);
        return CoversAnswer(settings);
    };
    CHECK(answer({}) == std::nullopt);
    CHECK(answer({{"download_covers", true}}) == true);
    CHECK(answer({{"download_covers", false}}) == false);
    // the setting before it: its default was on, so that's no yes
    CHECK(answer({{"desktop_libretro_thumbnails", true}}) == std::nullopt);
    CHECK(answer({{"desktop_libretro_thumbnails", false}}) == false);
    CHECK(answer({{"desktop_libretro_thumbnails", false}, {"download_covers", true}}) == true);
    CHECK(answer({{"desktop_libretro_thumbnails", true}, {"download_covers", false}}) == false);
    // the command line's
    Settings settings;
    settings.Set("download_covers", picojson::value(false), false);
    settings.Override("download_covers", Settings::ParseValue("true"));
    CHECK(CoversAnswer(settings) == true);
}

namespace
{

// a server on this computer that takes connections and never answers, so a request to it lasts until it's cancelled
class SilentServer
{
public:
    SilentServer()
    {
#ifdef _WIN32
        WSADATA data;
        (void)WSAStartup(MAKEWORD(2, 2), &data);
#endif
        Socket = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        auto* any = (sockaddr*)&address;
        if (bind(Socket, any, sizeof(address)) != 0 || listen(Socket, 16) != 0)
            return;
#ifdef _WIN32
        int size = sizeof(address);
#else
        socklen_t size = sizeof(address);
#endif
        if (getsockname(Socket, any, &size) == 0)
            Url = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    }
    ~SilentServer()
    {
#ifdef _WIN32
        closesocket(Socket);
        WSACleanup();
#else
        close(Socket);
#endif
    }
    SilentServer(const SilentServer&) = delete;

    std::string Url; // empty when it couldn't start

private:
#ifdef _WIN32
    SOCKET Socket;
#else
    int Socket;
#endif
};

MetadataSync::Config SyncWith(const std::string& url)
{
    MetadataSync::Config config;
    config.RaBase = config.MediaBase = config.ThumbnailsBase = config.DatUrl = config.GbaThumbnailsBase = config.GbaDatUrl = url;
    config.ApiDelayMs = 0;
    return config;
}

bool WaitUntil(const std::function<bool()>& isTrue)
{
    // well under a request's 20 s timeout, so a lost cancel is seen; Wine's WinHTTP ends a cancelled request only with it
#ifdef _WIN32
    constexpr int LIMIT_MS = 60000;
#else
    constexpr int LIMIT_MS = 5000;
#endif
    for (int i = 0; i < LIMIT_MS && !isTrue(); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return isTrue();
}

// a DS game that RetroAchievements' hash library has, looked up today, and its box art
void MakeSyncedGame(const Folders& folders)
{
    Rewrite(folders.Root / "roms" / "b.nds", MakeRom('b'));
    CHECK(folders.Scan().size() == 1);
    std::string now = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    CHECK(folders.Sql("INSERT INTO ra_hash_library VALUES ('" + HashOf(folders.Root / "roms" / "b.nds") + "', 7, 18);"
        "INSERT INTO sync_state VALUES ('hash_library_18', '" + now + "'), ('hash_library_78', '" + now + "')"));
    fs::path box = folders.Root / "profile" / "media" / "ra" / "7" / "box.png";
    fs::create_directories(box.parent_path());
    Rewrite(box, "image");
}

}

TEST(LibraryRead, noRequestLeavesBeforeTheYes)
{
    Folders folders("covers-off");
    MakeSyncedGame(folders);
    Rewrite(folders.Root / "roms" / "a.gba", MakeGba());
    folders.Scan({}, [&](Library& library)
    {
        MetadataSync metadata;
        MetadataSync::Config config = SyncWith("http://127.0.0.1:9");
        config.SyncNow = true;
        metadata.Open(library, config, "key", false);
        auto isIdle = [&] { return !metadata.Busy(); };
        metadata.Request();
        CHECK(WaitUntil(isIdle));
        CHECK(metadata.RequestCounts() == "0");
        metadata.SetApiKey("another key");
        CHECK(WaitUntil(isIdle));
        metadata.RefreshMetadata();
        CHECK(WaitUntil(isIdle));
        CHECK(metadata.RequestCounts() == "0");
        CHECK(!metadata.GetStatus().RetryLater && metadata.GetStatus().LastSync == 0);
        CHECK(library.Database().GetState("last_sync").empty());
        // the art on disk shows, and the ROM is hashed
        LibraryEntry game = EntryOf(*library.Entries(), "b.nds");
        CHECK(game.ArtSource == kArtRetroAchievements && !game.ArtFile.empty() && !game.Crc32.empty());

        // the yes starts a sync, with the hash library --sync-now asked for (the one stored is of today)
        metadata.SetCovers(true);
        CHECK(WaitUntil(isIdle));
        std::string counts = metadata.RequestCounts();
        CHECK(counts.find("hashlibrary 3") != std::string::npos);
        CHECK(counts.find("API_GetGame 1") != std::string::npos);
        CHECK(counts.find("dat 2") != std::string::npos);
        CHECK(metadata.GetStatus().RetryLater);

        // the no takes back the try that waits
        metadata.SetCovers(false);
        CHECK(WaitUntil(isIdle));
        CHECK(!metadata.GetStatus().RetryLater);
        CHECK(metadata.RequestCounts() == counts);
        CHECK(metadata.Close());
    });
}

TEST(LibraryRead, aNoStopsTheRunningSync)
{
    Folders folders("covers-stop");
    MakeSyncedGame(folders);
    SilentServer server;
    CHECK(!server.Url.empty());
    folders.Scan({}, [&](Library& library)
    {
        MetadataSync metadata;
        metadata.Open(library, SyncWith(server.Url), "key", true);
        for (int round = 1; round <= 3; round++)
        {
            // the request that gets no answer: API_GetGame's, one a round
            std::string counts = std::to_string(round) + " (API_GetGame " + std::to_string(round) + ")";
            metadata.SetCovers(true);
            if (round == 1)
                metadata.Request();
            CHECK(WaitUntil([&] { return metadata.RequestCounts() == counts; }));
            CHECK(metadata.Busy());
            metadata.SetCovers(false);
            CHECK(WaitUntil([&] { return !metadata.Busy(); }));
            metadata.Request();
            CHECK(WaitUntil([&] { return !metadata.Busy(); }));
            CHECK(metadata.RequestCounts() == counts);
        }
        // answers in a row, with the last one a no, wherever the worker is meanwhile
        for (int i = 0; i < 200; i++)
        {
            metadata.SetCovers(true);
            std::this_thread::sleep_for(std::chrono::microseconds(i * 5));
            metadata.SetCovers(false);
        }
        CHECK(WaitUntil([&] { return !metadata.Busy(); }));
        std::string counts = metadata.RequestCounts();
        metadata.Request();
        CHECK(WaitUntil([&] { return !metadata.Busy(); }));
        CHECK(metadata.RequestCounts() == counts);
        CHECK(!metadata.GetStatus().RetryLater);
        CHECK(metadata.Close());
    });
}

// ---------- one .sav for two listed games

TEST(LibraryRead, twoGamesOfOneSaveNameNameEachOther)
{
    Folders folders("gba-clash");
    fs::path roms = folders.Root / "roms";
    fs::create_directories(roms / "sub");
    std::string gbaZip = MakeZip(MakeGba(), std::string::npos, "game.gba");
    Rewrite(roms / "Plain.nds", MakeRom('a'));
    Rewrite(roms / "PLAIN.gba", MakeGba());
    Rewrite(roms / "sub" / "Other.gba", MakeGba());
    Rewrite(roms / "Other.nds", MakeRom('a'));
    Rewrite(roms / "Zip.zip", gbaZip);
    Rewrite(roms / "Zip.dsi", MakeRom('a'));
    Rewrite(roms / "Same.nds", MakeRom('a'));
    Rewrite(roms / "Same.dsi", MakeRom('a'));
    Rewrite(roms / "Both.gba", MakeGba());
    Rewrite(roms / "Both.zip", gbaZip);
    Rewrite(roms / "Bad.zip", MakeZip(MakeRom('a'), ARM9_AT));
    Rewrite(roms / "Bad.gba", MakeGba());
    std::vector<LibraryEntry> entries = folders.Scan({}, [&](Library& library)
    {
        // (a changed list keeps them)
        library.MarkPlayed(PathToUtf8(roms / "Plain.nds"));
    });
    CHECK(entries.size() == 12);
    CHECK(EntryOf(entries, "Plain.nds").SaveClash == "PLAIN.gba");
    CHECK(EntryOf(entries, "PLAIN.gba").SaveClash == "Plain.nds");
    CHECK(EntryOf(entries, "Zip.zip").SaveClash == "Zip.dsi");
    CHECK(EntryOf(entries, "Zip.dsi").SaveClash == "Zip.zip");
    for (const char* name : {"Other.gba", "Other.nds", "Same.nds", "Same.dsi", "Both.gba", "Both.zip", "Bad.zip", "Bad.gba"})
        CHECK(EntryOf(entries, name).SaveClash.empty());
    fs::remove(roms / "PLAIN.gba");
    CHECK(EntryOf(folders.Scan(), "Plain.nds").SaveClash.empty());
}

}
