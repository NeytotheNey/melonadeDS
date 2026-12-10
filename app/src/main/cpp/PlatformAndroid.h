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

/** Kernel thread ID of a Thread_Create thread, or 0 if it has not started. */
pid_t GetThreadTid(Thread* thread);

}
}

#endif
