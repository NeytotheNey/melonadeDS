#include "DisplayLoss.h"

#include <cstdio>
#include <cstring>
#include <utility>

#include <SDL.h>

namespace Frontend
{

#ifdef _WIN32

void SetDisplayLostHandler(std::function<void()> onLost) {}

#else

namespace
{

using IOErrorHandler = int (*)(void* display);

// Xlib hands its handler no pointer of the app's; set on the UI thread
std::function<void()> OnLost;

int OnIOError(void* display)
{
    // taken out, as what it calls may meet the lost display itself
    if (auto onLost = std::exchange(OnLost, nullptr))
        onLost();
    return 0;
}

}

void SetDisplayLostHandler(std::function<void()> onLost)
{
    OnLost = nullptr;
    const char* driver = SDL_GetCurrentVideoDriver();
    if (!onLost || !driver || strcmp(driver, "x11") != 0)
        return;
    // the library SDL has loaded; the app isn't linked to it
    void* xlib = SDL_LoadObject("libX11.so.6");
    auto setHandler = xlib ? reinterpret_cast<IOErrorHandler (*)(IOErrorHandler)>(SDL_LoadFunction(xlib, "XSetIOErrorHandler")) : nullptr;
    if (!setHandler)
    {
        fprintf(stderr, "display: its loss isn't watched (%s)\n", SDL_GetError());
        return;
    }
    OnLost = std::move(onLost);
    (void)setHandler(OnIOError);
}

#endif

}
