// The GL contexts the app asks for: OpenGL ES 3.2, or desktop OpenGL where Steam has to draw its overlay, which it can't over ES.
#pragma once

#include <string_view>

struct SDL_Window;

namespace Frontend
{

// Whether Steam started the app in a desktop session, from SteamGameId; in Game Mode gamescope draws the overlay itself.
inline bool IsSteamDesktopStart(const char* steamGameId, bool underGamescope)
{
    return steamGameId && *steamGameId && !underGamescope;
}

// Whether to ask for a desktop context: Steam's overlay draws in WGL and GLX swaps, so on Windows and X11 only, or [forced] by --desktop-gl.
inline bool WantsDesktopGL(bool steamDesktopStart, const char* videoDriver, bool forced)
{
    const std::string_view driver = videoDriver ? videoDriver : "";
    return forced || (steamDesktopStart && (driver == "windows" || driver == "x11"));
}

// What goes before a shader without a version: it's GLSL ES 1.00, which a desktop context would take as desktop GLSL 1.10.
inline const char* MissingVersionLine(std::string_view code)
{
    return code.starts_with("#version") ? "" : "#version 100\n";
}

// Has SDL make ES 3.2 contexts, or desktop ones that run the same `#version 320 es` shaders.
void SetGLAttributes(bool desktop);

// Whether this driver makes such a desktop context, tried with a hidden window; logs why not.
bool CanUseDesktopGL();

struct GLContexts
{
    void* Ui = nullptr;  // the UI thread's, which presents, on the main window; left current
    void* Emu = nullptr; // the emulator thread's, which shares with it, on a hidden window of its own
    SDL_Window* EmuWindow = nullptr;
    void* EffectBuild = nullptr; // EffectBuildThread's, the same way; null if it can't be made
    SDL_Window* EffectBuildWindow = nullptr;
};

// Makes the UI's and the emulator thread's contexts, or none, with SDL's error saying why.
bool MakeGLContexts(SDL_Window* window, GLContexts& contexts);

}
