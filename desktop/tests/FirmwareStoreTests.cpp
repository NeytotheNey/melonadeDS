// What games change in the firmware: kept in the profile's file, never in the dump, and never in the way of a start or a sleep
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "SPI_Firmware.h"

#include "FirmwareStore.h"
#include "Test.h"

// the core's, whose file (SPI.cpp) needs the whole console
namespace melonDS
{

u16 CRC16(const u8* data, u32 len, u32 start)
{
    constexpr u16 blarg[8] = {0xC0C1, 0xC181, 0xC301, 0xC601, 0xCC01, 0xD801, 0xF001, 0xA001};

    for (u32 i = 0; i < len; i++)
    {
        start ^= data[i];

        for (int j = 0; j < 8; j++)
        {
            if (start & 0x1)
            {
                start >>= 1;
                start ^= (blarg[j] << (7-j));
            }
            else
                start >>= 1;
        }
    }

    return start & 0xFFFF;
}

}

using namespace Frontend;
using namespace melonDS;
namespace fs = std::filesystem;

namespace
{

using Clock = std::chrono::steady_clock;

struct Folder
{
    explicit Folder(const char* name) : Path(fs::temp_directory_path() / name)
    {
        std::error_code ec;
        fs::remove_all(Path, ec);
        fs::create_directories(Path, ec);
    }
    ~Folder()
    {
        std::error_code ec;
        fs::remove_all(Path, ec);
    }
    fs::path Path;
};

// a firmware as large as a DS's, with a header and user data that make sense
Firmware MakeDump()
{
    Firmware generated(0);
    std::vector<u8> bytes(0x40000, 0x5A);
    memcpy(bytes.data(), generated.Buffer(), 0x200);
    memcpy(bytes.data() + 0x3F400, generated.GetExtendedAccessPointPosition(), 0xC00);
    Firmware dump(bytes.data(), (u32)bytes.size());
    dump.GetHeader().UserSettingsOffset = 0x3FE00 >> 3;
    dump.GetHeader().Identifier = {'M', 'A', 'C', 'P'};
    return dump;
}

void SetNickname(Firmware& firmware, char16_t letter)
{
    auto& user = firmware.GetEffectiveUserData();
    user.Nickname[0] = letter;
    user.UpdateChecksum();
}

std::vector<u8> ReadAll(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return std::vector<u8>(std::istreambuf_iterator<char>(in), {});
}

void WriteAll(const fs::path& file, const std::vector<u8>& bytes)
{
    std::ofstream(file, std::ios::binary).write((const char*)bytes.data(), (std::streamsize)bytes.size());
}

bool AreSame(const Firmware& a, const Firmware& b)
{
    return a.Length() == b.Length() && memcmp(a.Buffer(), b.Buffer(), a.Length()) == 0;
}

}

TEST(FirmwareStore, aDumpsChangesComeBackAndItsCodeNever)
{
    Folder folder("melonade-tests-firmware-dump");
    Firmware dump = MakeDump(), running = dump;
    fs::path file = DumpFirmwareFile(folder.Path, dump);
    CHECK(!ApplyFirmwareFile(file, running));
    FirmwareStore store;
    store.Open(file, running);
    SetNickname(running, u'X');
    running.Buffer()[0x1000] = 0;
    store.OnWrite(running);
    CHECK(store.IsPending());
    store.Close();
    Firmware next = dump;
    CHECK(ApplyFirmwareFile(file, next));
    CHECK(next.GetEffectiveUserData().Nickname[0] == u'X');
    CHECK(next.Buffer()[0x1000] == 0x5A);
    CHECK(memcmp(next.Buffer(), dump.Buffer(), 0x3FA00) == 0);
    // another dump has a file of its own
    dump.Buffer()[0x2000] = 1;
    CHECK(DumpFirmwareFile(folder.Path, dump) != file);
}

TEST(FirmwareStore, nothingIsWrittenForTheSameBytes)
{
    Folder folder("melonade-tests-firmware-same");
    Firmware dump = MakeDump();
    fs::path file = DumpFirmwareFile(folder.Path, dump);
    FirmwareStore store;
    store.Open(file, dump);
    store.OnWrite(dump);
    CHECK(!store.IsPending());
    store.Close();
    CHECK(!fs::exists(file));
}

TEST(FirmwareStore, aChangeTakenBackHoldsUpNothingInTheNextGame)
{
    Folder folder("melonade-tests-firmware-taken-back");
    Firmware dump = MakeDump(), running = dump;
    fs::path file = DumpFirmwareFile(folder.Path, dump);
    FirmwareStore store;
    store.Open(file, running);
    SetNickname(running, u'X');
    store.OnWrite(running);
    store.OnWrite(dump);
    // both within the second before a write
    store.Close();
    CHECK(!fs::exists(file));
    store.Open(file, dump);
    CHECK(!store.IsPending());
    // a change in that game still counts
    store.OnWrite(running);
    CHECK(store.IsPending());
    store.Close();
    CHECK(ApplyFirmwareFile(file, dump));
    CHECK(AreSame(dump, running));
}

TEST(FirmwareStore, aDamagedFileIsLeftOut)
{
    Folder folder("melonade-tests-firmware-damaged");
    const Firmware dump = MakeDump();
    fs::path file = DumpFirmwareFile(folder.Path, dump);
    for (size_t size : {(size_t)0, (size_t)100, (size_t)0x600, (size_t)0x601, (size_t)100000})
    {
        WriteAll(file, std::vector<u8>(size, 0));
        Firmware firmware = dump;
        CHECK(!ApplyFirmwareFile(file, firmware));
        CHECK(AreSame(firmware, dump));
    }
    // a dump whose header points past its end
    Firmware broken = dump;
    broken.GetHeader().UserSettingsOffset = 0xFFFF;
    CHECK(!ApplyFirmwareFile(file, broken));
    FirmwareStore store;
    store.Open(file, broken);
    store.OnWrite(broken);
    CHECK(!store.IsPending());
}

TEST(FirmwareStore, aFileThatCannotBeReadIsNotReplaced)
{
#ifndef _WIN32
    if (geteuid() == 0)
        return;
    Folder folder("melonade-tests-firmware-unreadable");
    Firmware dump = MakeDump(), running = dump;
    fs::path file = DumpFirmwareFile(folder.Path, dump);
    const std::vector<u8> settings(100, 7);
    WriteAll(file, settings);
    fs::permissions(file, fs::perms::none);
    CHECK(!ApplyFirmwareFile(file, running));
    FirmwareStore store;
    store.Open(file, running);
    SetNickname(running, u'X');
    store.OnWrite(running);
    CHECK(!store.IsPending());
    CHECK(store.LastResult() == FirmwareStore::Result::Failed);
    store.Close();
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    CHECK(ReadAll(file) == settings);
#endif
}

TEST(FirmwareStore, wifiSettingsThatCannotBeReadAreNotDamaged)
{
    Folder folder("melonade-tests-firmware-wifi-unreadable");
    // a folder in its place opens on Linux, but every read fails
    fs::path file = folder.Path / "wfcsettings.bin";
    fs::create_directory(file);
    CHECK(PrepareGeneratedFirmwareFile(folder.Path) == file);
    CHECK(fs::is_directory(file));
    CHECK(!fs::exists(folder.Path / "wfcsettings.bin.bad"));
}

TEST(FirmwareStore, aFileThatCannotBeWrittenHoldsUpNothing)
{
    Folder folder("melonade-tests-firmware-unwritable");
    // a file where the folder should be
    WriteAll(folder.Path / "profile", {1});
    Firmware dump = MakeDump(), running = dump;
    fs::path file = DumpFirmwareFile(folder.Path / "profile", dump);
    CHECK(!ApplyFirmwareFile(file, running));
    FirmwareStore store;
    store.Open(file, running);
    SetNickname(running, u'X');
    auto start = Clock::now();
    store.OnWrite(running);
    while (store.IsPending() && Clock::now() - start < std::chrono::seconds(5))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    // under the 1.9 s a sleep waits at most
    CHECK(Clock::now() - start < std::chrono::milliseconds(1900));
    CHECK(store.LastResult() == FirmwareStore::Result::Failed);
    start = Clock::now();
    store.Close();
    CHECK(Clock::now() - start < std::chrono::milliseconds(500));
    CHECK(store.LastResult() == FirmwareStore::Result::Failed);
}

TEST(FirmwareStore, aWriteThatWorksAfterAFailedOneIsTold)
{
    Folder folder("melonade-tests-firmware-recovered");
    WriteAll(folder.Path / "profile", {1});
    Firmware dump = MakeDump(), running = dump;
    fs::path file = DumpFirmwareFile(folder.Path / "profile", dump);
    FirmwareStore store;
    store.Open(file, running);
    CHECK(store.LastResult() == FirmwareStore::Result::Fine);
    SetNickname(running, u'X');
    store.OnWrite(running);
    while (store.IsPending())
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(store.LastResult() == FirmwareStore::Result::Failed);
    fs::remove(folder.Path / "profile");
    fs::create_directory(folder.Path / "profile");
    // the game's end tries again
    store.Close();
    CHECK(store.LastResult() == FirmwareStore::Result::Recovered);
    CHECK(fs::exists(file));
    store.Open(file, running);
    CHECK(store.LastResult() == FirmwareStore::Result::Fine);
}

TEST(FirmwareStore, theGeneratedFirmwareKeepsItsWifiSettingsOnly)
{
    Folder folder("melonade-tests-firmware-generated");
    fs::path file = PrepareGeneratedFirmwareFile(folder.Path);
    CHECK(file == folder.Path / "wfcsettings.bin");
    Firmware firmware(0);
    FirmwareStore store;
    store.Open(file, firmware);
    // the player's name is a setting's
    SetNickname(firmware, u'X');
    store.OnWrite(firmware);
    CHECK(!store.IsPending());
    firmware.GetAccessPoints()[1].SSID[0] = 'a';
    firmware.GetAccessPoints()[1].UpdateChecksum();
    store.OnWrite(firmware);
    store.Close();
    std::vector<u8> bytes = ReadAll(file);
    CHECK(bytes.size() == 0x900);
    if (bytes.size() != 0x900)
        return;
    CHECK(memcmp(bytes.data(), firmware.GetExtendedAccessPointPosition(), bytes.size()) == 0);
    // an intact one stays, a damaged one is set aside
    PrepareGeneratedFirmwareFile(folder.Path);
    CHECK(fs::exists(file));
    std::vector<u8> damaged = bytes;
    damaged[0x620] ^= 1;
    WriteAll(file, damaged);
    PrepareGeneratedFirmwareFile(folder.Path);
    CHECK(ReadAll(folder.Path / "wfcsettings.bin.bad") == damaged);
    // the damaged access point is the firmware's own again, which it was, and the others stay
    CHECK(ReadAll(file) == bytes);
    for (size_t point = 0; point < 3; point++)
        damaged[0x620 + point * 0x100] = 0x55;
    for (const std::vector<u8>& useless : {damaged, std::vector<u8>(100)})
    {
        WriteAll(file, useless);
        PrepareGeneratedFirmwareFile(folder.Path);
        CHECK(!fs::exists(file));
        CHECK(ReadAll(folder.Path / "wfcsettings.bin.bad") == useless);
    }
}
