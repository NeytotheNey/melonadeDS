// ROM reads that fail or are cancelled partway, and the rows an older build stored from them
#ifndef _WIN32
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "Library.h"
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

// a zip of [rom] in deflate's stored blocks, the one at [damagedAt] of a type that doesn't exist, so the size is the same either way
std::string MakeZip(const std::string& rom, size_t damagedAt = std::string::npos)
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
    const std::string name = "game.nds";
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
    // library.db as an older build left it, every row with a short read's hash and no title
    bool MakeOldRowsWrong() const
    {
        // (fails on a build without the columns, where there's nothing to undo)
        (void)Sql("PRAGMA user_version = 3; ALTER TABLE roms DROP COLUMN read_checked; ALTER TABLE play_history DROP COLUMN play_time");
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
    return data && ReadRomInfo(*data, 1, info) ? info.RaHash : std::string();
}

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
    CHECK(ReadRomInfo(whole, 1, info));
    CHECK(info.Title == "Test Game");
    CHECK(info.RaHash.size() == 32);
    CHECK(whole.Reads > 3);
    for (int failing = 1; failing <= whole.Reads; failing++)
    {
        WatchedData data(OpenRomFile(file), [&](int read) { return read != failing; });
        CHECK(!ReadRomInfo(data, 1, info));
        CHECK(data.Failed());
    }
    // cut off behind the opened file's back, past its header
    std::unique_ptr<RomData> data = OpenRomFile(file);
    fs::resize_file(file, ARM9_AT + 0x10);
    CHECK(!ReadRomInfo(*data, 1, info));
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
        CHECK(!ReadRomInfo(data, 1, info));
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

}
