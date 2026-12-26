#ifndef PLATFORMANDROID_H
#define PLATFORMANDROID_H

#include <string>
#include <sys/types.h>
#include "Platform.h"

namespace melonDS
{
namespace Platform
{

melonDS::Platform::FileHandle* OpenInternalFile(const std::string path, FileMode mode);

/** Writes a whole save file; false when any part of it failed. */
bool WriteSaveFile(const std::string& path, const u8* data, u32 length);

/** Kernel thread ID of a Thread_Create thread, or 0 if it has not started. */
pid_t GetThreadTid(Thread* thread);

/** The build of Compute's shaders or Vulkan's pipelines that has run for 1 s or more as (programs done << 16) | count, or 0 when none has. */
int GetShownShaderBuild();

}
}

#endif
