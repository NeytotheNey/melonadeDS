#include "RewindStates.h"

#include <algorithm>
#include <cstdio>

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
    for (auto state = window.rewindStates.rbegin(); state != window.rewindStates.rend(); ++state)
    {
        // (one that couldn't be saved has no content)
        if (state->bufferContentSize > 0 && state->screenshotSize >= size)
            list.States.push_back({state->frame, std::vector<unsigned char>(state->screenshot, state->screenshot + size)});
    }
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
