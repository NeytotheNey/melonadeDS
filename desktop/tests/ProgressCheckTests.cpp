// The RetroAchievements progress framing check (ProgressCheck): what rcheevos writes passes, and crafted or cut progress is refused
#include <cstdint>
#include <cstring>
#include <vector>

#include "rcheevos.h"
#include "retroachievements/ProgressCheck.h"
#include "Test.h"

using namespace MelonDSAndroid::RetroAchievements;

namespace Tests
{

static uint32_t PeekZero(uint32_t address, uint32_t numBytes, void* ud)
{
    return 0;
}

static void IgnoreEvent(const rc_runtime_event_t* event)
{
}

// The progress rcheevos writes for one achievement with a hit count, after a few frames
static std::vector<uint8_t> WrittenProgress()
{
    rc_runtime_t runtime;
    rc_runtime_init(&runtime);
    std::vector<uint8_t> progress;
    if (rc_runtime_activate_achievement(&runtime, 1, "0xH0001=0.10._0xH0002=1", nullptr, 0) == RC_OK)
    {
        for (int i = 0; i < 3; i++)
            rc_runtime_do_frame(&runtime, IgnoreEvent, PeekZero, nullptr, nullptr);
        progress.resize(rc_runtime_progress_size(&runtime, nullptr));
        if (progress.empty() || rc_runtime_serialize_progress_sized(progress.data(), (uint32_t) progress.size(), &runtime, nullptr) != RC_OK)
            progress.clear();
    }
    rc_runtime_destroy(&runtime);
    return progress;
}

static void Put32(std::vector<uint8_t>& bytes, uint32_t value)
{
    for (int i = 0; i < 4; i++)
        bytes.push_back((uint8_t) (value >> (i * 8)));
}

TEST(ProgressCheck, whatRcheevosWritesPasses)
{
    std::vector<uint8_t> progress = WrittenProgress();

    CHECK(progress.size() > 28);
    CHECK(isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, emptyRuntimePasses)
{
    // A state saved with no set loaded: the marker, DONE and the hash only
    rc_runtime_t runtime;
    rc_runtime_init(&runtime);
    std::vector<uint8_t> progress(rc_runtime_progress_size(&runtime, nullptr));
    bool isWritten = progress.size() == 28 && rc_runtime_serialize_progress_sized(progress.data(), 28, &runtime, nullptr) == RC_OK;
    rc_runtime_destroy(&runtime);

    CHECK(isWritten);
    CHECK(isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, cutProgressIsRefused)
{
    std::vector<uint8_t> progress = WrittenProgress();
    CHECK(!progress.empty());

    for (size_t size : { (size_t) 0, (size_t) 4, (size_t) 27, progress.size() / 2, progress.size() - 1 })
        CHECK(!isProgressWellFormed(progress.data(), size));
    CHECK(!isProgressWellFormed(nullptr, progress.size()));
}

TEST(ProgressCheck, changedByteFailsTheHash)
{
    std::vector<uint8_t> progress = WrittenProgress();
    CHECK(!progress.empty());

    // A hit count inside the achievement chunk, which the framing alone would not catch
    progress[progress.size() - 30] ^= 1;
    CHECK(!isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, wrappingAchievementLengthIsRefused)
{
    // 28 bytes: marker, ACHV with a length that wraps the 32-bit offset back to 4, id 0; rcheevos loops forever on it
    std::vector<uint8_t> progress;
    Put32(progress, 0x0A504152);
    Put32(progress, 0x56484341);
    Put32(progress, 0xFFFFFFF8);
    Put32(progress, 0);
    progress.resize(28, 0);

    CHECK(!isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, wrappingMemrefLengthIsRefused)
{
    // MREF with a length near 4 GiB, from which rcheevos takes the count of 16-byte entries it reads
    std::vector<uint8_t> progress;
    Put32(progress, 0x0A504152);
    Put32(progress, 0x4645524D);
    Put32(progress, 0xFFFFFFFC);
    progress.resize(28, 0);

    CHECK(!isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, variableCountPastTheChunkIsRefused)
{
    std::vector<uint8_t> progress;
    Put32(progress, 0x0A504152);
    Put32(progress, 0x53524156);
    Put32(progress, 4);
    Put32(progress, 0xFFFFFFFF);
    Put32(progress, 0x454E4F44);
    Put32(progress, 16);
    progress.resize(progress.size() + 16, 0);

    CHECK(!isProgressWellFormed(progress.data(), progress.size()));
}

TEST(ProgressCheck, progressWithoutDoneIsRefused)
{
    std::vector<uint8_t> progress = WrittenProgress();
    CHECK(progress.size() > 24);

    // The DONE chunk renamed to an unknown one of the same length
    memcpy(progress.data() + progress.size() - 24, "XXXX", 4);
    CHECK(!isProgressWellFormed(progress.data(), progress.size()));
}

}
