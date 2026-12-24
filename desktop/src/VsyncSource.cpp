#include "VsyncSource.h"

#ifdef _WIN32
#include <windows.h>
#include <dxgi.h>
#include <SDL_syswm.h>
#else
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#endif

#include <chrono>
#include <cstdio>

#include "MonotonicClock.h"

namespace Frontend
{

namespace
{

// how often the thread checks which monitor the window is on, in vsyncs (on Linux, whether the UI thread said it changed)
constexpr int MONITOR_CHECK_VSYNCS = 16;
// a wait that returns sooner than this after the last one didn't wait for a vertical blank (a display that's off or gone)
constexpr int64_t MIN_VSYNC_INTERVAL_NS = 1000000;
// Stop()'s wait for the thread
constexpr auto STOP_TIMEOUT = std::chrono::milliseconds(500);
// the pause before the thread looks for an output again after its wait failed
constexpr auto RETRY_PAUSE = std::chrono::milliseconds(16);
// Linux: the same while no output matches, which reads every card again
constexpr auto NO_OUTPUT_PAUSE = std::chrono::seconds(1);
// Linux: failed DRM waits in a row before the swaps take over, so one failure doesn't move the grid to their phase
constexpr int MAX_WAIT_FAILURES = 3;

template <typename T> void Release(T*& object)
{
    if (object)
        object->Release();
    object = nullptr;
}

#ifdef _WIN32
// the output that shows [monitor], or null; [factory] is made again when the displays changed since it was
IDXGIOutput* FindOutput(IDXGIFactory1*& factory, HMONITOR monitor)
{
    if (factory && !factory->IsCurrent())
        Release(factory);
    if (!factory && FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory)))
    {
        factory = nullptr;
        return nullptr;
    }
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++)
    {
        IDXGIOutput* output = nullptr;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; o++)
        {
            DXGI_OUTPUT_DESC desc;
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor)
            {
                Release(adapter);
                return output;
            }
            Release(output);
        }
        Release(adapter);
    }
    return nullptr;
}
#else
// a connected connector on a running CRTC: its card's node, its name as the kernel gives it (DP-4), the CRTC's index and mode
struct DrmOutput
{
    std::string Card;
    std::string Connector;
    int Pipe = 0;
    int Width = 0, Height = 0, RefreshHz = 0;
};

// a card's primary node; opening one that has no master (the compositor switched away) made us master, which the compositor needs back
int OpenCard(const std::string& path)
{
    int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
    if (fd >= 0 && drmIsMaster(fd))
        drmDropMaster(fd);
    return fd;
}

// the first line of a sysfs file, or empty
std::string ReadLine(const std::filesystem::path& path)
{
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    return line;
}

// whether sysfs shows [card] (card1) with a connected, enabled connector (card1-DP-4/status and /enabled), read without opening the
// card, which would wake a sleeping GPU
bool DrivesDisplay(const std::string& card)
{
    std::error_code error;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator("/sys/class/drm", error))
        if (entry.path().filename().string().rfind(card + "-", 0) == 0 && ReadLine(entry.path() / "status") == "connected"
            && ReadLine(entry.path() / "enabled") == "enabled")
            return true;
    return false;
}

// every output of every /dev/dri/card* that drives a display; a card this user can't open has none
std::vector<DrmOutput> ListOutputs()
{
    std::vector<DrmOutput> outputs;
    std::error_code error;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator("/dev/dri", error))
    {
        std::string card = entry.path().filename().string();
        if (card.rfind("card", 0) != 0 || !DrivesDisplay(card))
            continue;
        int fd = OpenCard(entry.path().string());
        if (fd < 0)
            continue;
        drmModeRes* resources = drmModeGetResources(fd);
        for (int i = 0; resources && i < resources->count_connectors; i++)
        {
            // the current state, without probing the connectors again
            drmModeConnector* connector = drmModeGetConnectorCurrent(fd, resources->connectors[i]);
            drmModeEncoder* encoder = connector && connector->connection == DRM_MODE_CONNECTED && connector->encoder_id
                ? drmModeGetEncoder(fd, connector->encoder_id) : nullptr;
            drmModeCrtc* crtc = encoder && encoder->crtc_id ? drmModeGetCrtc(fd, encoder->crtc_id) : nullptr;
            for (int pipe = 0; crtc && crtc->mode_valid && pipe < resources->count_crtcs; pipe++)
            {
                if (resources->crtcs[pipe] != crtc->crtc_id)
                    continue;
                const char* type = drmModeGetConnectorTypeName(connector->connector_type);
                outputs.push_back({entry.path().string(), std::string(type ? type : "Unknown") + "-" + std::to_string(connector->connector_type_id),
                    pipe, crtc->mode.hdisplay, crtc->mode.vdisplay, (int)crtc->mode.vrefresh});
            }
            drmModeFreeCrtc(crtc);
            drmModeFreeEncoder(encoder);
            drmModeFreeConnector(connector);
        }
        drmModeFreeResources(resources);
        close(fd);
    }
    return outputs;
}

// whether SDL's display name has [connector] as a word of its own: "DP-4" in "... DP-4-DP1080P60" (Wayland) or "DP-4 22\"" (X11), not
// in "eDP-4" or "DP-41"
bool NamesConnector(const std::string& displayName, const std::string& connector)
{
    for (size_t at = displayName.find(connector); at != std::string::npos; at = displayName.find(connector, at + 1))
    {
        size_t end = at + connector.size();
        if ((at == 0 || !isalnum((unsigned char)displayName[at - 1])) && (end == displayName.size() || !isdigit((unsigned char)displayName[end])))
            return true;
    }
    return false;
}

// The output that shows SDL's display: the only one whose connector its name has, else the only one at its mode of those whose connector
// it has (all of them when none has: SDL2 on Xorg names a display by its monitor). False when that leaves none or more than one (two
// cards' DP-1, two monitors alike with nameless displays, or the display on a GPU without DRM and another output at its mode).
bool FindOutput(const std::string& displayName, int width, int height, int refreshHz, DrmOutput& found)
{
    std::vector<DrmOutput> all = ListOutputs();
    std::vector<DrmOutput> named;
    for (const DrmOutput& output : all)
        if (NamesConnector(displayName, output.Connector))
            named.push_back(output);
    if (named.size() == 1)
    {
        found = named[0];
        return true;
    }
    const std::vector<DrmOutput>& pool = named.empty() ? all : named;
    int matches = 0;
    for (const DrmOutput& output : pool)
    {
        if (output.Width == width && output.Height == height && abs(output.RefreshHz - refreshHz) <= 1)
        {
            found = output;
            matches++;
        }
    }
    return matches == 1;
}
#endif

}

VsyncSource::~VsyncSource()
{
    Stop();
}

bool VsyncSource::Start(SDL_Window* window)
{
    if (Handle.joinable() || SwapFallback)
        return true;
#ifdef _WIN32
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!window || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS)
    {
        fprintf(stderr, "vsync: no window handle, frames aren't paced to the display\n");
        return false;
    }
    {
        std::lock_guard guard(Shared->Lock);
        // a thread Stop() left waiting still writes the tracker, which has one writer at a time
        if (!Shared->Exited)
        {
            fprintf(stderr, "vsync: the last vsync thread hasn't ended, frames aren't paced to the display\n");
            return false;
        }
        Shared->Exited = false;
    }
    Shared->Window = info.info.win.window;
    Shared->StopRequested = false;
    Handle = std::thread(Run, Shared);
    return true;
#else
    // a test switch: the swaps or the timer, whatever the DRM outputs
    const char* forced = getenv("MELONADE_TEST_VSYNC_SOURCE");
    std::string force = forced ? forced : "";
    if (force == "timer")
    {
        printf("vsync: no source (MELONADE_TEST_VSYNC_SOURCE=timer), frames use the timer\n");
        return false;
    }
    if (!window)
    {
        fprintf(stderr, "vsync: no window, frames aren't paced to the display\n");
        return false;
    }
    {
        std::lock_guard guard(Shared->Lock);
        // a thread Stop() left waiting still writes the tracker, which has one writer at a time
        if (!Shared->Exited)
        {
            fprintf(stderr, "vsync: the last vsync thread hasn't ended, frames aren't paced to the display\n");
            return false;
        }
    }
    OnDisplayChanged(window);
    // the swaps until the thread's DRM waits work, and whenever they stop working
    SwapFallback = true;
    {
        std::lock_guard guard(Shared->Lock);
        Shared->ThreadFeeds = false;
    }
    if (force == "swap")
    {
        printf("vsync: the main window's swaps (MELONADE_TEST_VSYNC_SOURCE=swap)\n");
        return true;
    }
    {
        std::lock_guard guard(Shared->Lock);
        Shared->Exited = false;
    }
    Shared->TestBadCrtc = force == "bad-crtc";
    Shared->StopRequested = false;
    Handle = std::thread(Run, Shared);
    return true;
#endif
}

void VsyncSource::OnDisplayChanged(SDL_Window* window)
{
#ifndef _WIN32
    Display display;
    int index = SDL_GetWindowDisplayIndex(window);
    SDL_DisplayMode mode;
    if (index >= 0)
    {
        const char* name = SDL_GetDisplayName(index);
        display.Name = name ? name : "";
        if (SDL_GetCurrentDisplayMode(index, &mode) == 0)
        {
            display.Width = mode.w;
            display.Height = mode.h;
            display.RefreshHz = mode.refresh_rate;
        }
    }
    std::lock_guard guard(Shared->Lock);
    Shared->Shown = display;
    Shared->ShownChanges++;
    Shared->LookAgain.notify_all();
#endif
}

void VsyncSource::OnSwap(int64_t ns)
{
    if (SwapFallback)
        Publish(*Shared, ns, false);
}

void VsyncSource::Publish(State& state, int64_t vsyncNs, bool fromThread)
{
    {
        std::lock_guard guard(state.Lock);
        // the tracker has one writer at a time: the swaps only while the thread's waits don't work
        if (!fromThread && state.ThreadFeeds)
            return;
        state.Tracker.onVsync(vsyncNs);
        state.Count++;
    }
    state.Signal.notify_all();
}

void VsyncSource::Stop()
{
    SwapFallback = false;
    if (!Handle.joinable())
        return;
    bool exited;
    {
        std::unique_lock lock(Shared->Lock);
        Shared->StopRequested = true;
        Shared->LookAgain.notify_all();
        exited = Shared->Signal.wait_for(lock, STOP_TIMEOUT, [this] { return Shared->Exited; });
    }
    if (exited)
        Handle.join();
    else
    {
        fprintf(stderr, "vsync: the vsync thread is still waiting for the display; it's left to end on its own\n");
        Handle.detach();
    }
}

uint64_t VsyncSource::Count() const
{
    std::lock_guard guard(Shared->Lock);
    return Shared->Count;
}

uint64_t VsyncSource::WaitAfter(uint64_t seen, int timeoutMs) const
{
    std::unique_lock lock(Shared->Lock);
    if (!SwapFallback || Shared->ThreadFeeds)
        Shared->Signal.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return Shared->Count != seen; });
    return Shared->Count;
}

void VsyncSource::Run(std::shared_ptr<State> state)
{
#ifdef _WIN32
    // woken as close to the vertical blank as it can be, since its time is the grid every paced frame starts on
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    HWND window = (HWND)state->Window;
    IDXGIFactory1* factory = nullptr;
    IDXGIOutput* output = nullptr;
    HMONITOR monitor = nullptr;
    int sinceCheck = 0;
    int64_t lastReturnNs = 0;
    while (!state->StopRequested.load())
    {
        if (!output || ++sinceCheck >= MONITOR_CHECK_VSYNCS)
        {
            sinceCheck = 0;
            HMONITOR now = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            if (!output || now != monitor)
            {
                Release(output);
                output = FindOutput(factory, now);
                monitor = now;
                if (output)
                {
                    DXGI_OUTPUT_DESC desc;
                    if (SUCCEEDED(output->GetDesc(&desc)))
                        printf("vsync: waiting on %ls\n", desc.DeviceName);
                }
            }
        }
        // no output for the window's monitor (the displays changing): tried again in a moment, with no vsyncs meanwhile
        if (!output)
        {
            Sleep(16);
            continue;
        }
        HRESULT result = output->WaitForVBlank();
        int64_t nowNs = monotonicNanos();
        bool waited = nowNs - lastReturnNs >= MIN_VSYNC_INTERVAL_NS;
        lastReturnNs = nowNs;
        if (FAILED(result) || !waited)
        {
            // the output went away or doesn't wait: found again (with a new factory if the displays changed) after a pause
            Release(output);
            Sleep(16);
            continue;
        }
        Publish(*state, nowNs, true);
    }
    Release(output);
    Release(factory);
#else
    // the kernel's time of each vblank (CLOCK_MONOTONIC, the DRM default), so a late wake doesn't move the grid; a client that isn't
    // DRM master (the compositor is) may wait for vblanks
    int fd = -1;
    int pipe = 0;
    std::string outputName;  // the open output, for the log
    std::string feeding;     // what feeds the tracker, as last logged: logged again only when it changes
    int failures = 0;        // failed waits in a row
    uint64_t seenChanges = 0;
    int sinceCheck = 0;
    int64_t lastVsyncNs = 0;
    // the vblanks feed the tracker, or (not [vblanks]) the swaps do
    auto feedFrom = [&](bool vblanks, const std::string& what)
    {
        if (what == feeding)
            return;
        feeding = what;
        {
            std::lock_guard guard(state->Lock);
            state->ThreadFeeds = vblanks;
        }
        printf("vsync: %s\n", what.c_str());
        fflush(stdout); // so a log that stamps the lines, as Steam's in the journal, has its time
    };
    while (!state->StopRequested.load())
    {
        if (fd >= 0 && ++sinceCheck >= MONITOR_CHECK_VSYNCS)
        {
            sinceCheck = 0;
            std::lock_guard guard(state->Lock);
            if (state->ShownChanges != seenChanges)
            {
                close(fd);
                fd = -1;
            }
        }
        if (fd < 0)
        {
            Display display;
            {
                std::lock_guard guard(state->Lock);
                display = state->Shown;
                seenChanges = state->ShownChanges;
            }
            DrmOutput output;
            if (FindOutput(display.Name, display.Width, display.Height, display.RefreshHz, output))
            {
                fd = OpenCard(output.Card);
                // the test switch's CRTC that isn't there, whose waits fail
                pipe = state->TestBadCrtc ? 31 : output.Pipe;
                outputName = output.Card + " " + output.Connector + " (" + std::to_string(output.Width) + "x" + std::to_string(output.Height)
                    + " at " + std::to_string(output.RefreshHz) + " Hz)";
            }
            // no output for the window's display (no card this user can open, no DRM driver for it, no single match, the displays
            // changing): the swaps until one is found, looked for again in a moment
            if (fd < 0)
            {
                feedFrom(false, "the main window's swaps (no DRM output for the display \"" + display.Name + "\")");
                std::unique_lock lock(state->Lock);
                state->LookAgain.wait_for(lock, NO_OUTPUT_PAUSE, [&] { return state->StopRequested.load() || state->ShownChanges != seenChanges; });
                continue;
            }
        }
        drmVBlank vblank = {};
        vblank.request.type = (drmVBlankSeqType)(DRM_VBLANK_RELATIVE | ((pipe << DRM_VBLANK_HIGH_CRTC_SHIFT) & DRM_VBLANK_HIGH_CRTC_MASK));
        vblank.request.sequence = 1;
        int result = drmWaitVBlank(fd, &vblank);
        int error = errno;
        int64_t vsyncNs = (int64_t)vblank.reply.tval_sec * 1000000000LL + (int64_t)vblank.reply.tval_usec * 1000LL;
        if (result != 0 || vsyncNs - lastVsyncNs < MIN_VSYNC_INTERVAL_NS)
        {
            // the CRTC went off or away, has no vblanks (simpledrm), or the wait didn't wait: the output is found again (the card opened
            // again) after a pause, and after a few failures in a row the swaps take over until a wait works
            close(fd);
            fd = -1;
            if (++failures >= MAX_WAIT_FAILURES)
                feedFrom(false, "the main window's swaps (DRM vblanks of " + outputName + " fail: "
                    + (result != 0 ? strerror(error) : "the wait doesn't wait") + ")");
            std::this_thread::sleep_for(RETRY_PAUSE);
            continue;
        }
        failures = 0;
        feedFrom(true, "DRM vblanks of " + outputName);
        lastVsyncNs = vsyncNs;
        Publish(*state, vsyncNs, true);
    }
    if (fd >= 0)
        close(fd);
#endif
    {
        std::lock_guard guard(state->Lock);
        state->Exited = true;
    }
    state->Signal.notify_all();
}

}
