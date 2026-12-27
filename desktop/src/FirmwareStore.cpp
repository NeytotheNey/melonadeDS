#include "FirmwareStore.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>

#include <unistd.h>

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

// false for a file that is there but gives an error; what it had would be lost under the next change
bool IsReadable(const fs::path& file)
{
    if (IsMissing(file))
        return true;
    std::ifstream in(file, std::ios::binary);
    in.ignore(std::numeric_limits<std::streamsize>::max());
    return in.is_open() && !in.bad();
}

// another melonadeDS on the same profile may write the same file
bool WriteFirmwareFile(const fs::path& file, const std::vector<u8>& bytes)
{
    return WriteFileAtomically(file, bytes.data(), bytes.size(), ("." + std::to_string(getpid()) + ".tmp").c_str(), true);
}

}

fs::path PrepareGeneratedFirmwareFile(const fs::path& profileDir)
{
    fs::path file = profileDir / "wfcsettings.bin";
    std::vector<u8> bytes;
    // (one that can't be read isn't a damaged one, and FirmwareStore::Open says so)
    if (!IsReadable(file) || !ReadExactly(file, ACCESS_POINTS_SIZE, bytes))
        return file;
    constexpr size_t POINTS = 3;
    size_t damaged = bytes.empty() ? POINTS : 0;
    for (size_t i = 0; !bytes.empty() && i < POINTS; i++)
    {
        Firmware::WifiAccessPoint point;
        u8* place = bytes.data() + POINTS * sizeof(Firmware::ExtendedWifiAccessPoint) + i * sizeof(point);
        memcpy(point.Bytes, place, sizeof(point));
        u16 stored = point.Checksum;
        point.UpdateChecksum();
        if (point.Checksum == stored)
            continue;
        damaged++;
        // the first one is the network every generated firmware has
        point = i == 0 ? Firmware::WifiAccessPoint(0) : Firmware::WifiAccessPoint();
        memcpy(place, point.Bytes, sizeof(point));
    }
    if (damaged == 0)
        return file;
    fs::path aside = file;
    aside += ".bad";
    std::error_code ec;
    fs::rename(file, aside, ec);
    bool isKept = !ec && damaged < POINTS && WriteFirmwareFile(file, bytes);
    fprintf(stderr, "firmware: %s is damaged, so %s Wi-Fi settings start over%s\n", PathToUtf8(file).c_str(), isKept ? "some" : "the",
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
    Latest = Saved = RegionBytes(firmware);
    // a change the last game took back was never written, so it still waits
    IsWaiting = false;
    IsClosing = false;
    Last = Result::Fine;
    if (!IsReadable(file))
    {
        fprintf(stderr, "firmware: %s is there but can't be read, so it stays as it is and changed settings hold for this run only\n",
            PathToUtf8(file).c_str());
        return;
    }
    File = file;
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
        if (IsClosing || bytes.empty() || bytes == Latest)
            return;
        Latest = std::move(bytes);
        // a file that couldn't be read stays as it is
        if (File.empty())
        {
            Last = Result::Failed;
            return;
        }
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

FirmwareStore::Result FirmwareStore::LastResult()
{
    std::lock_guard guard(Lock);
    return Last;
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
    bool isWritten = WriteFirmwareFile(file, bytes);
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
    if (!isWritten)
        Last = Result::Failed;
    else if (Last == Result::Failed)
        Last = Result::Recovered;
}

}
