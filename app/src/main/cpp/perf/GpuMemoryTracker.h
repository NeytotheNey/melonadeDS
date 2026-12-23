#ifndef GPUMEMORYTRACKER_H
#define GPUMEMORYTRACKER_H

#include <cstdint>

// Counts the GPU memory the app's native code allocates: the GL allocation calls are wrapped at link time (-Wl,--wrap in app/CMakeLists.txt)
namespace GpuMemoryTracker
{

/** Bytes of the textures, buffers and renderbuffers alive now, plus Vulkan's memory and what the Kotlin side reported; any thread. */
int64_t getTotalBytes();

/** Adds [deltaBytes] (negative when freed) for allocations the Kotlin side makes through android.opengl, which the wrap can't see. */
void addKotlinBytes(int64_t deltaBytes);

}

#endif //GPUMEMORYTRACKER_H
