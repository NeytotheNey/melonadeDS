// The shared rewind window: how many states it keeps, and that running out of memory leaves it at the size it has
#include "Test.h"

#include <fstream>

#ifndef _WIN32
#include <sys/resource.h>
#include <unistd.h>
#endif

#include "RewindManager.h"

using namespace melonDS;

namespace
{

constexpr size_t STATE_BYTES = 20 * 1024 * 1024, PICTURE_BYTES = 256 * 384 * 4;

int Newest(RewindManager& manager) { return manager.GetRewindWindow().front().frame; }
int Oldest(RewindManager& manager) { return manager.GetRewindWindow().back().frame; }

}

TEST(RewindManager, theOldestStateMakesRoom)
{
    RewindManager manager(true, 3, 1, 1024, PICTURE_BYTES);
    for (int frame = 60; frame <= 300; frame += 60)
    {
        CHECK(manager.ShouldCaptureState(frame));
        manager.PrepareNextRewindSaveState();
        CHECK(manager.GetNextRewindSaveState(frame) != nullptr);
    }
    CHECK_EQ(3, (int)manager.GetRewindWindow().size());
    CHECK_EQ(300, Newest(manager));
    CHECK_EQ(180, Oldest(manager));
}

#ifndef _WIN32

namespace
{

// no more address space than [extra] bytes while it lives
struct MemoryLimit
{
    rlimit Before {};

    explicit MemoryLimit(size_t extra)
    {
        getrlimit(RLIMIT_AS, &Before);
        size_t pages = 0;
        std::ifstream("/proc/self/statm") >> pages;
        rlimit limited = Before;
        limited.rlim_cur = pages * (size_t)sysconf(_SC_PAGESIZE) + extra;
        setrlimit(RLIMIT_AS, &limited);
    }
    ~MemoryLimit() { setrlimit(RLIMIT_AS, &Before); }
};

}

TEST(RewindManager, withoutMemoryTheWindowKeepsItsSize)
{
    RewindManager manager(true, 100, 1, STATE_BYTES, PICTURE_BYTES);
    CHECK(manager.GetNextRewindSaveState(60) && manager.GetNextRewindSaveState(120));
    {
        // room for a state, but not for the rest of the app
        MemoryLimit limit(3 * STATE_BYTES);
        manager.PrepareNextRewindSaveState();
        CHECK(manager.GetNextRewindSaveState(180) != nullptr);
    }
    CHECK_EQ(2, (int)manager.GetRewindWindow().size());
    CHECK_EQ(180, Newest(manager));
    CHECK_EQ(120, Oldest(manager));
    // new settings try again
    manager.RequestSettings(true, 100, 1);
    manager.ApplyPendingSettings();
    CHECK(manager.GetNextRewindSaveState(240) != nullptr);
    CHECK_EQ(3, (int)manager.GetRewindWindow().size());
}

TEST(RewindManager, withoutMemoryForTheFirstStateThereIsNone)
{
    RewindManager manager(true, 100, 1, STATE_BYTES, PICTURE_BYTES);
    MemoryLimit limit(STATE_BYTES / 2);
    manager.PrepareNextRewindSaveState();
    CHECK(manager.GetNextRewindSaveState(60) == nullptr);
    CHECK(manager.GetRewindWindow().empty());
}

#endif
