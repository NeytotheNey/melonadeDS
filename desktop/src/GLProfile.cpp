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
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    contexts.EmuWindow = MakeHiddenWindow("melonadeDS emulator");
    contexts.Emu = contexts.EmuWindow ? SDL_GL_CreateContext(contexts.EmuWindow) : nullptr;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    if (!contexts.Emu)
    {
        const std::string error = SDL_GetError();
        if (contexts.EmuWindow)
            SDL_DestroyWindow(contexts.EmuWindow);
        SDL_GL_DeleteContext(contexts.Ui);
        contexts = {};
        SDL_SetError("the emulator's: %s", error.c_str());
        return false;
    }
    // SDL made the new context current here; it's the emulator thread's
    SDL_GL_MakeCurrent(contexts.EmuWindow, nullptr);
    SDL_GL_MakeCurrent(window, contexts.Ui);
    return true;
}

}
