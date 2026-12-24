// Whether the app runs under gamescope (SteamOS Game Mode), which shows one window and none of the desktop's dialogs.
#pragma once

#include <SDL_stdinc.h>

namespace Frontend
{

inline bool IsUnderGamescope()
{
    // gamescope gives it to what it starts and takes WAYLAND_DISPLAY away, so a desktop session never has it
    static const bool isSet = [] { const char* display = SDL_getenv("GAMESCOPE_WAYLAND_DISPLAY"); return display && *display; }();
    return isSet;
}

}
