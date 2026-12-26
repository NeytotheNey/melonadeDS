// What games change in the firmware, kept in a file of the profile; the user's own dump is only ever read.
#pragma once

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "types.h"

namespace melonDS { class Firmware; }

namespace Frontend
{

// The file for the generated firmware's Wi-Fi settings, the app's, which the shared code reads; a damaged one is set aside first.
std::filesystem::path PrepareGeneratedFirmwareFile(const std::filesystem::path& profileDir);
// The file for what games change in this dump; every dump has its own.
std::filesystem::path DumpFirmwareFile(const std::filesystem::path& profileDir, const melonDS::Firmware& dump);
// Lays [file]'s changes over [firmware], a dump's copy in memory; false without a file, or when it's damaged, which changes nothing.
bool ApplyFirmwareFile(const std::filesystem::path& file, melonDS::Firmware& firmware);

class FirmwareStore
{
public:
    // the last change's way to the file
    enum class Result
    {
        // written, on its way, or none yet
        Fine,
        Failed,
        // written after a failure
        Recovered,
    };

    ~FirmwareStore() { Close(); }

    // Before the game runs: [firmware] is what it starts with, and later changes go to [file].
    void Open(const std::filesystem::path& file, const melonDS::Firmware& firmware);
    // After the game's last frame; what isn't in the file yet is written now.
    void Close();
    // Emulator thread: the game wrote into the firmware
    void OnWrite(const melonDS::Firmware& firmware);
    // Any thread: a change is about to be written; one that couldn't be isn't waited for
    bool IsPending();
    // Any thread: how the writes of the game opened last went, also after Close
    Result LastResult();

private:
    void Run();
    // under Lock, which it lets go while it writes
    void Write(std::unique_lock<std::mutex>& lock);

    std::mutex Lock;
    std::condition_variable Wake;
    std::filesystem::path File;
    std::vector<melonDS::u8> Latest, Saved;
    std::chrono::steady_clock::time_point Due;
    bool IsWaiting = false;
    bool IsClosing = false;
    Result Last = Result::Fine;
    std::thread Writer;
};

}
