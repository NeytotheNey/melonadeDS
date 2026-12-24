#include "MicInput.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

#include "types.h"
#include "frontend/mic_blow.h"

namespace Frontend
{

namespace
{

constexpr size_t BLOW_SAMPLES = sizeof(mic_blow) / sizeof(mic_blow[0]);
// the core asks again for each sample while it gets none, so this is about 0.1 s without sound
constexpr int EMPTY_READS_TO_SILENCE = 4800;

}

// Kept by the thread too, which may outlive the MicInput when a device hangs.
struct MicInput::Shared
{
    // guards the flags below; never held during a call to the device
    std::mutex Lock;
    std::condition_variable Changed;
    bool IsWanted = false, IsClosing = false, WasAdded = false, WasRemoved = false, WasTold = false, HasEnded = false;
    std::atomic_bool IsOpen = false, HasFailed = false;
    // the thread's
    std::unique_ptr<MicDevice> Device;
    MicRing Ring;
};

MicInput::MicInput(std::unique_ptr<MicDevice> device) : State(std::make_shared<Shared>())
{
    State->Device = std::move(device);
}

MicInput::~MicInput()
{
    (void)Close(std::chrono::milliseconds(250));
}

void MicInput::Start()
{
    // the core starts it again after each state load
    if (!IsStarted)
        State->Ring.Clear();
    IsStarted = true;
}

void MicInput::Stop()
{
    IsStarted = false;
}

int MicInput::Read(int16_t* out, int count)
{
    if (count <= 0)
        return 0;
    ReadCount.store(ReadCount.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    int source = IsOn ? ActiveSource.load() : (int)NONE;
    if (source == BLOW)
    {
        for (int done = 0; done < count;)
        {
            int length = (int)std::min<size_t>(count - done, BLOW_SAMPLES - BlowPosition);
            memcpy(out + done, mic_blow + BlowPosition, length * sizeof(int16_t));
            BlowPosition = (BlowPosition + length) % BLOW_SAMPLES;
            done += length;
        }
        return count;
    }
    if (source == DEVICE && State->IsOpen)
    {
        int taken = State->Ring.Read(out, count);
        EmptyReads = taken > 0 ? 0 : std::min(EmptyReads + 1, EMPTY_READS_TO_SILENCE);
        // without a sample the core repeats the last one, which is only right for a moment
        if (EmptyReads < EMPTY_READS_TO_SILENCE)
            return taken;
    }
    memset(out, 0, count * sizeof(int16_t));
    return count;
}

void MicInput::ApplySource()
{
    ActiveSource = GameSource >= 0 ? GameSource : GlobalSource;
}

void MicInput::EndGame()
{
    IsStarted = false;
    SeenReads = ReadCount;
    IsOn = true;
    SetGameSource(-1);
    SetWanted(false);
    std::lock_guard guard(State->Lock);
    State->WasTold = false;
}

void MicInput::Update(bool isRunning, int64_t nowMs)
{
    uint32_t reads = ReadCount.load(std::memory_order_relaxed);
    bool wasRead = reads != SeenReads;
    SeenReads = reads;
    if (wasRead)
        LastReadMs = nowMs;
    bool isLingering = IsWanted && nowMs - LastReadMs < LINGER_MS;
    SetWanted(isRunning && IsOn && ActiveSource == DEVICE && (wasRead || isLingering));
}

void MicInput::SetWanted(bool isWanted)
{
    if (isWanted == IsWanted || !State->Device)
        return;
    IsWanted = isWanted;
    {
        std::lock_guard guard(State->Lock);
        State->IsWanted = isWanted;
    }
    State->Changed.notify_all();
    if (isWanted && !Worker.joinable())
        Worker = std::thread(Run, State);
}

void MicInput::OnDeviceAdded()
{
    std::lock_guard guard(State->Lock);
    State->WasAdded = true;
    State->WasTold = false;
    State->Changed.notify_all();
}

void MicInput::OnDeviceRemoved()
{
    std::lock_guard guard(State->Lock);
    State->WasRemoved = true;
    State->Changed.notify_all();
}

bool MicInput::TakeFailure()
{
    return State->HasFailed.exchange(false);
}

bool MicInput::Close(std::chrono::milliseconds patience)
{
    if (!Worker.joinable())
        return true;
    std::unique_lock lock(State->Lock);
    State->IsClosing = true;
    State->Changed.notify_all();
    bool hasEnded = State->Changed.wait_for(lock, patience, [this] { return State->HasEnded; });
    lock.unlock();
    hasEnded ? Worker.join() : Worker.detach();
    return hasEnded;
}

void MicInput::Run(std::shared_ptr<Shared> shared)
{
    Shared& s = *shared;
    bool isOpen = false;
    // not tried again until a device comes or the game asks anew
    bool hasFailed = false;
    std::unique_lock lock(s.Lock);
    while (!s.IsClosing)
    {
        bool wasRemoved = std::exchange(s.WasRemoved, false);
        if (std::exchange(s.WasAdded, false) || !s.IsWanted)
            hasFailed = false;
        if (isOpen && (!s.IsWanted || wasRemoved))
        {
            // unplugged, and still wanted: the system's next one is opened after it
            s.IsOpen = isOpen = false;
            lock.unlock();
            s.Device->Close();
            printf("microphone: closed\n");
            lock.lock();
        }
        else if (!isOpen && s.IsWanted && !hasFailed)
        {
            lock.unlock();
            bool isOpened = s.Device->Open(s.Ring);
            printf("microphone: %s\n", isOpened ? "open" : "can't be opened, so the game hears silence");
            lock.lock();
            s.IsOpen = isOpen = isOpened;
            hasFailed = !isOpened;
            if (!isOpened && s.IsWanted && !std::exchange(s.WasTold, true))
                s.HasFailed = true;
        }
        else if (!isOpen)
            s.Changed.wait(lock);
        else if (s.Changed.wait_for(lock, std::chrono::milliseconds(s.Device->CheckMs())) == std::cv_status::timeout)
        {
            lock.unlock();
            bool isAlive = s.Device->Check(s.Ring);
            lock.lock();
            s.WasRemoved |= !isAlive;
        }
    }
    s.IsOpen = false;
    lock.unlock();
    if (isOpen)
    {
        s.Device->Close();
        printf("microphone: closed\n");
    }
    lock.lock();
    s.HasEnded = true;
    s.Changed.notify_all();
}

}
