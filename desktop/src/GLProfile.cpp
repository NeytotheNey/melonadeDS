#include "GLProfile.h"

#include <SDL.h>

#include <cstdio>
#include <string>

#include "pc_gl.h"

namespace Frontend
{

namespace
{

SDL_Window* MakeHiddenWindow(const char* title)
{
    return SDL_CreateWindow(title, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
}

bool Compiles(const char* source)
{
    GLuint shader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    glDeleteShader(shader);
    return compiled == GL_TRUE;
}

// A context that shares with [ui], which is current on [window] and stays so, for another thread: on a hidden window of its own; null with SDL's error.
SDL_GLContext MakeSharedContext(SDL_Window* window, SDL_GLContext ui, const char* title, SDL_Window*& sharedWindow)
{
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    sharedWindow = MakeHiddenWindow(title);
    SDL_GLContext context = sharedWindow ? SDL_GL_CreateContext(sharedWindow) : nullptr;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    if (context)
    {
        // SDL made the new context current here
        SDL_GL_MakeCurrent(sharedWindow, nullptr);
        SDL_GL_MakeCurrent(window, ui);
        return context;
    }
    const std::string error = SDL_GetError();
    if (sharedWindow)
        SDL_DestroyWindow(sharedWindow);
    sharedWindow = nullptr;
    SDL_GL_MakeCurrent(window, ui);
    SDL_SetError("%s", error.c_str());
    return nullptr;
}

// what the current desktop context lacks for the app's shaders, or null
const char* FindMissing()
{
    if (!SDL_GL_ExtensionSupported("GL_ARB_ES3_2_compatibility"))
        return "no GL_ARB_ES3_2_compatibility";
    // main loads the functions again for the context it keeps
    PcGl_Load([](const char* name) { return SDL_GL_GetProcAddress(name); });
    if (!glCreateShader || !glShaderSource || !glCompileShader || !glGetShaderiv || !glDeleteShader)
        return "no shader functions";
    if (!Compiles("#version 320 es\nprecision highp float;\nout vec4 color;\nvoid main() { color = vec4(1.0); }\n"))
        return "it doesn't compile GLSL ES 3.20";
    if (!Compiles("#version 100\nprecision highp float;\nvoid main() { gl_FragColor = vec4(1.0); }\n"))
        return "it doesn't compile GLSL ES 1.00";
    return nullptr;
}

}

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
    SDL_Window* window = MakeHiddenWindow("melonadeDS GL check");
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : nullptr;
    const std::string error = context ? "" : SDL_GetError();
    const char* missing = context ? FindMissing() : error.c_str();
    if (missing)
        printf("GL: no desktop OpenGL 4.5 context for the ES 3.20 shaders (%s), staying on OpenGL ES\n", missing);
    if (context)
        SDL_GL_DeleteContext(context);
    if (window)
        SDL_DestroyWindow(window);
    return !missing;
}

bool MakeGLContexts(SDL_Window* window, GLContexts& contexts)
{
    contexts.Ui = SDL_GL_CreateContext(window);
    if (!contexts.Ui)
        return false;
    SDL_GL_MakeCurrent(window, contexts.Ui);
    contexts.Emu = MakeSharedContext(window, contexts.Ui, "melonadeDS emulator", contexts.EmuWindow);
    if (!contexts.Emu)
    {
        const std::string error = SDL_GetError();
        SDL_GL_DeleteContext(contexts.Ui);
        contexts = {};
        SDL_SetError("the emulator's: %s", error.c_str());
        return false;
    }
    // here and not at the first effect, as a shared context needs the other one current on the thread that makes it
    contexts.EffectBuild = MakeSharedContext(window, contexts.Ui, "melonadeDS effects", contexts.EffectBuildWindow);
    if (!contexts.EffectBuild)
        fprintf(stderr, "GL: no context to build the Lua effects' programs in (%s), so the UI thread builds them\n", SDL_GetError());
    return true;
}

}
