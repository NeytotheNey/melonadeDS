// The DS microphone: silence, a blowing sound or a recording device, which a thread of its own opens only while a game listens to it.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

#include "MicRing.h"

namespace Frontend
{

// What records; every call is on MicInput's thread and may block
class MicDevice
{
public:
    virtual ~MicDevice() = default;
    // records into [ring] from a thread of its own until Close
    virtual bool Open(MicRing& ring) = 0;
    virtual void Close() = 0;
    // called every CheckMs while it's open; false when the device is gone
    virtual bool Check(MicRing& ring) = 0;
    virtual int CheckMs() const = 0;
};

class MicInput
{
public:
    // the app's MicSource
    enum Source { NONE, BLOW, DEVICE };
    // The device stays open this long after the core's last read, so a slow frame or a short break doesn't close and open it.
    static constexpr int64_t LINGER_MS = 1500;

    // [device] null: none can be opened, and the source DEVICE is silent
    explicit MicInput(std::unique_ptr<MicDevice> device);
    ~MicInput();
    MicInput(const MicInput&) = delete;
    MicInput& operator=(const MicInput&) = delete;

    // Emulator thread (the core's Mic_Start, Mic_Stop and Mic_ReadInput); none of them waits for anything
    void Start();
    void Stop();
    int Read(int16_t* out, int count);

    // The rest is the UI thread's.
    void SetSource(int source) { GlobalSource = source; ApplySource(); }
    // the running game's own source, or less than 0 for the setting's
    void SetGameSource(int source) { GameSource = source; ApplySource(); }
    int GetGameSource() const { return GameSource; }
    // the one in use
    int GetSource() const { return ActiveSource; }
    // the player's Toggle microphone
    void SetEnabled(bool isEnabled) { IsOn = isEnabled; }
    bool IsEnabled() const { return IsOn; }
    // back to the setting's source, switched on, with nothing listening; the emulator thread has ended
    void EndGame();
    // each pass of the main loop: the device opened or closed, soon and on its own thread; [isRunning]: a game runs and isn't paused
    void Update(bool isRunning, int64_t nowMs);
    // a recording device was plugged in or unplugged
    void OnDeviceAdded();
    void OnDeviceRemoved();
    // true once after the device couldn't be opened: once a game, and again after one was plugged in
    bool TakeFailure();
    // Closes the device and ends the thread; false when that took longer than [patience], and the thread is left behind.
    bool Close(std::chrono::milliseconds patience);

private:
    struct Shared;
    static void Run(std::shared_ptr<Shared> shared);
    void ApplySource();
    void SetWanted(bool isWanted);

    std::shared_ptr<Shared> State;
    std::thread Worker;
    // written by the UI thread, read by the emulator thread
    std::atomic<int> ActiveSource = NONE;
    std::atomic_bool IsOn = true;
    // Written by the emulator thread, read by the UI thread: reads tell who listens, as a DS asleep never calls Mic_Stop.
    std::atomic<uint32_t> ReadCount = 0;

    // the UI thread's
    int GlobalSource = NONE, GameSource = -1;
    bool IsWanted = false;
    uint32_t SeenReads = 0;
    int64_t LastReadMs = 0;
    // the emulator thread's
    bool IsStarted = false;
    size_t BlowPosition = 0;
    int EmptyReads = 0;
};

}
