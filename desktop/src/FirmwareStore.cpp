#include "FirmwareStore.h"

#include <cstdio>
#include <cstring>
#include <fstream>

#include "CRC32.h"
#include "SPI_Firmware.h"

#include "FileUtil.h"
#include "Settings.h"

using namespace melonDS;
namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

// the firmware writes its settings in many small pieces
constexpr std::chrono::milliseconds WRITE_DELAY(1000);
constexpr size_t ACCESS_POINTS_SIZE = 3 * (sizeof(Firmware::ExtendedWifiAccessPoint) + sizeof(Firmware::WifiAccessPoint));

struct Region { u32 Start = 0, Size = 0; };

// The part a game can change: the Wi-Fi settings, and in a dump the user data after them; empty when the header makes no sense.
Region ChangingRegion(const Firmware& firmware)
{
    if (!firmware.Buffer())
        return {};
    u32 userData = firmware.GetUserDataOffset(), length = firmware.Length();
    if (userData < ACCESS_POINTS_SIZE + 0x100 || userData > length || length - userData < 2 * sizeof(Firmware::UserData))
        return {};
    bool isGenerated = firmware.GetHeader().Identifier == GENERATED_FIRMWARE_IDENTIFIER;
    bool hasExtended = isGenerated || firmware.GetHeader().ConsoleType == Firmware::FirmwareConsoleType::DSi;
    u32 start = hasExtended ? firmware.GetExtendedAccessPointOffset() : firmware.GetWifiAccessPointOffset();
    return {start, isGenerated ? (u32)ACCESS_POINTS_SIZE : length - start};
}

std::vector<u8> RegionBytes(const Firmware& firmware)
{
    Region region = ChangingRegion(firmware);
    return std::vector<u8>(firmware.Buffer() + region.Start, firmware.Buffer() + region.Start + region.Size);
}

bool HasUserData(const Firmware& firmware)
{
    return firmware.GetUserData()[0].ChecksumValid() || firmware.GetUserData()[1].ChecksumValid();
}

// false without a file; one that isn't [size] long reads as empty
bool ReadExactly(const fs::path& file, size_t size, std::vector<u8>& bytes)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return false;
    bytes.resize(size + 1);
    in.read((char*)bytes.data(), (std::streamsize)bytes.size());
    if ((size_t)in.gcount() == size)
        bytes.resize(size);
    else
        bytes.clear();
    return true;
}

}

fs::path PrepareGeneratedFirmwareFile(const fs::path& profileDir)
{
    fs::path file = profileDir / "wfcsettings.bin";
    std::vector<u8> bytes;
    if (!ReadExactly(file, ACCESS_POINTS_SIZE, bytes))
        return file;
    bool isIntact = !bytes.empty();
    for (size_t i = 0; isIntact && i < 3; i++)
    {
        Firmware::WifiAccessPoint point;
        memcpy(point.Bytes, bytes.data() + 3 * sizeof(Firmware::ExtendedWifiAccessPoint) + i * sizeof(point), sizeof(point));
        u16 stored = point.Checksum;
        point.UpdateChecksum();
        isIntact = point.Checksum == stored;
    }
    if (isIntact)
        return file;
    fs::path aside = file;
    aside += ".bad";
    std::error_code ec;
    fs::rename(file, aside, ec);
    fprintf(stderr, "firmware: %s is damaged, so the Wi-Fi settings start over%s\n", PathToUtf8(file).c_str(),
        ec ? "" : " (it's kept as wfcsettings.bin.bad)");
    return file;
}

fs::path DumpFirmwareFile(const fs::path& profileDir, const Firmware& dump)
{
    char name[48];
    snprintf(name, sizeof(name), "firmware-%s-%08x.bin", dump.GetHeader().ConsoleType == Firmware::FirmwareConsoleType::DSi ? "dsi" : "ds",
        CRC32(dump.Buffer(), (int)dump.Length()));
    return profileDir / name;
}

bool ApplyFirmwareFile(const fs::path& file, Firmware& firmware)
{
    Region region = ChangingRegion(firmware);
    std::vector<u8> bytes;
    if (region.Size == 0 || !ReadExactly(file, region.Size, bytes))
        return false;
    if (!bytes.empty())
    {
        Firmware changed = firmware;
        memcpy(changed.Buffer() + region.Start, bytes.data(), bytes.size());
        if (HasUserData(changed) || !HasUserData(firmware))
        {
            firmware = std::move(changed);
            return true;
        }
    }
    fprintf(stderr, "firmware: %s is damaged, so the firmware starts as your dump has it\n", PathToUtf8(file).c_str());
    return false;
}

void FirmwareStore::Open(const fs::path& file, const Firmware& firmware)
{
    Close();
    std::lock_guard guard(Lock);
    File = file;
    Latest = Saved = RegionBytes(firmware);
    IsClosing = false;
}

void FirmwareStore::Close()
{
    {
        std::lock_guard guard(Lock);
        IsClosing = true;
    }
    Wake.notify_all();
    if (Writer.joinable())
        Writer.join();
    std::lock_guard guard(Lock);
    File.clear();
}

void FirmwareStore::OnWrite(const Firmware& firmware)
{
    std::vector<u8> bytes = RegionBytes(firmware);
    {
        std::lock_guard guard(Lock);
        if (File.empty() || IsClosing || bytes.empty() || bytes == Latest)
            return;
        Latest = std::move(bytes);
        Due = std::chrono::steady_clock::now() + WRITE_DELAY;
        IsWaiting = true;
        if (!Writer.joinable())
            Writer = std::thread([this] { Run(); });
    }
    Wake.notify_all();
}

bool FirmwareStore::IsPending()
{
    std::lock_guard guard(Lock);
    return IsWaiting;
}

void FirmwareStore::Run()
{
    std::unique_lock lock(Lock);
    while (!IsClosing)
    {
        if (!IsWaiting)
            Wake.wait(lock);
        else if (std::chrono::steady_clock::now() < Due)
            Wake.wait_until(lock, Due);
        else
            Write(lock);
    }
    // also what an earlier try couldn't write
    if (Latest != Saved)
        Write(lock);
}

void FirmwareStore::Write(std::unique_lock<std::mutex>& lock)
{
    std::vector<u8> bytes = Latest;
    fs::path file = File;
    lock.unlock();
    bool isWritten = WriteFileAtomically(file, bytes.data(), bytes.size(), ".tmp", true);
    if (isWritten)
        printf("firmware: settings saved to %s\n", PathToUtf8(file).c_str());
    else
        fprintf(stderr, "firmware: can't write %s, so the changed settings hold for this run only\n", PathToUtf8(file).c_str());
    lock.lock();
    // a change made meanwhile has its own time
    if (Latest == bytes)
        IsWaiting = false;
    if (isWritten)
        Saved = std::move(bytes);
}

}
