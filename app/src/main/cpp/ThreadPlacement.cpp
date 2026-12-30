#include "ThreadPlacement.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#include "MelonLog.h"

// Android's THREAD_PRIORITY_AUDIO: over the render and UI threads, which wake at the same vsync, and each frame makes the sound too
static constexpr int FRAME_THREAD_NICE = -16;
// A little below the default, as Android's THREAD_PRIORITY_BACKGROUND would make a build take much longer
static constexpr int BUILD_THREAD_NICE = 4;
// The kernel gives a device's fastest core 1024; small cores are 160 to 380, and a design without small cores starts at about 700
static constexpr int SMALL_CORE_MAX_CAPACITY = 512;

/** The kernel's capacity of [cpu], or 0 when it does not say (kernels for cores that are all the same). */
static int readCpuCapacity(int cpu)
{
    char path[64];
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpu_capacity", cpu);
    FILE* file = fopen(path, "re");
    if (!file)
        return 0;
    int capacity = 0;
    if (fscanf(file, "%d", &capacity) != 1)
        capacity = 0;
    fclose(file);
    return capacity;
}

void placeFrameThread(pid_t tid)
{
    if (setpriority(PRIO_PROCESS, tid, FRAME_THREAD_NICE) != 0)
        LOG_WARN(LOG_TAG_CORE, "couldn't raise the frame thread's priority: %s", strerror(errno));

    cpu_set_t cpus;
    if (sched_getaffinity(tid, sizeof(cpus), &cpus) != 0)
        return;
    int cpuCount = (int) sysconf(_SC_NPROCESSORS_CONF);
    for (int cpu = 0; cpu < cpuCount && cpu < CPU_SETSIZE; cpu++)
    {
        int capacity = readCpuCapacity(cpu);
        if (capacity > 0 && capacity < SMALL_CORE_MAX_CAPACITY)
            CPU_CLR(cpu, &cpus);
    }
    // Fails with no core left, which keeps the thread where it was
    if (sched_setaffinity(tid, sizeof(cpus), &cpus) != 0)
        LOG_WARN(LOG_TAG_CORE, "couldn't keep the frame thread off the small cores: %s", strerror(errno));
}

void placeBuildThread()
{
    if (setpriority(PRIO_PROCESS, gettid(), BUILD_THREAD_NICE) != 0)
        LOG_WARN(LOG_TAG_CORE, "couldn't lower a build thread's priority: %s", strerror(errno));
}
