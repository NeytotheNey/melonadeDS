#include "GLProfile.h"

#include <SDL.h>

#include <cstdio>

namespace Frontend
{

void SetGLAttributes(bool desktop)
{
    // core, as most of the games Steam's overlay draws over; nothing here needs the compatibility profile
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, desktop ? SDL_GL_CONTEXT_PROFILE_CORE : SDL_GL_CONTEXT_PROFILE_ES);
    // GL_ARB_ES3_2_compatibility needs 4.5
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, desktop ? 4 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, desktop ? 5 : 2);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
}

bool CanUseDesktopGL()
{
    SetGLAttributes(true);
    SDL_Window* window = SDL_CreateWindow("melonadeDS GL check", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 16, 16,
        SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : nullptr;
    const bool usable = context && SDL_GL_ExtensionSupported("GL_ARB_ES3_2_compatibility");
    if (!usable)
    {
        printf("GL: Steam's overlay won't show, no desktop OpenGL 4.5 context with the ES 3.20 shaders (%s)\n",
            context ? "no GL_ARB_ES3_2_compatibility" : SDL_GetError());
    }
    if (context)
        SDL_GL_DeleteContext(context);
    if (window)
        SDL_DestroyWindow(window);
    return usable;
}

}
