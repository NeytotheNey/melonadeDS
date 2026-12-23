// The core's images shared between Vulkan and OpenGL, in a hidden window's context
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "GpuTest.h"
#include "VulkanShared.h"

// for the core's GL extension functions, with a context current
void* PcGl_GetProcAddress(const char* name)
{
    return SDL_GL_GetProcAddress(name);
}

namespace Tests
{

}
