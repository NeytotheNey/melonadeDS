#include "RewindStates.h"

#include <algorithm>
#include <cstdio>
#include <new>

#include <SDL.h>

#include "MelonInstance.h"

#include "CommandLine.h"
#include "RunConfig.h"

namespace Frontend
{

uint64_t MemoryBytes()
{
    return (uint64_t)std::max(SDL_GetSystemRAM(), 0) * 1024 * 1024;
}

RewindMemory ComputerRewindMemory()
{
    // Windows sets memory aside for a buffer as it's made, the others as it's written
#ifdef _WIN32
    constexpr bool countsWholeBuffers = true;
#else
    constexpr bool countsWholeBuffers = false;
#endif
    return {MemoryBytes(), countsWholeBuffers};
}

Ui::RewindList ListRewindStates(MelonDSAndroid::MelonInstance& instance)
{
    // the last capture's picture may still be on its way from the GPU
    instance.finishRewindScreenshot(true);
    melonDS::RewindWindow window = instance.getRewindWindow();
    Ui::RewindList list;
    list.CurrentFrame = window.currentFrame;
    list.Width = window.screenshotWidth;
    list.Height = window.screenshotHeight;
    size_t size = (size_t)list.Width * list.Height * 4;
    try
    {
        for (const melonDS::RewindSaveState& state : window.rewindStates)
        {
            // (one that couldn't be saved has no content)
            if (state.bufferContentSize > 0 && state.screenshotSize >= size)
                list.States.push_back({state.frame, std::vector<unsigned char>(state.screenshot, state.screenshot + size)});
        }
    }
    catch (const std::bad_alloc&)
    {
        fprintf(stderr, "rewind: no memory for the pictures of all %d states\n", (int)window.rewindStates.size());
    }
    std::reverse(list.States.begin(), list.States.end());
    return list;
}

bool LoadRewindState(const Options& opts, MelonDSAndroid::MelonInstance& instance, int frame)
{
    std::list<melonDS::RewindSaveState> states = instance.getRewindWindow().rewindStates;
    auto state = std::find_if(states.begin(), states.end(), [frame](const melonDS::RewindSaveState& s) { return s.frame == frame; });
    if (state == states.end() || state->bufferContentSize == 0 || !instance.loadRewindState(*state))
    {
        fprintf(stderr, "rewind: the state of frame %d didn't load\n", frame);
        return false;
    }
    SetDateTime(opts, *instance.getNds());
    printf("rewind: back to frame %d\n", frame);
    return true;
}

}
