// The core's frame interpolation lock (GPU3D_HalfCamera.h's IsSwapRhythmSteady), from which VBlanks brought a new scene
#include <string>

#include "GPU3D_HalfCamera.h"
#include "Test.h"

namespace Tests
{

namespace
{

// [swaps] repeated for 60 VBlanks, 1 a new scene, oldest first; how many of the scenes after the first 8 VBlanks lock
std::pair<int, int> CountLocked(const std::string& swaps)
{
    uint32_t history = 0;
    std::pair<int, int> lockedOfScenes = {0, 0};
    for (int i = 0; i < 60; i++)
    {
        const bool isSwap = swaps[i % swaps.size()] == '1';
        history = (history << 1) | (isSwap ? 1 : 0);
        if (i < 8 || !isSwap)
            continue;
        lockedOfScenes.first += melonDS::HalfCamera::IsSwapRhythmSteady(history, melonDS::HalfCamera::LockVBlanks) ? 1 : 0;
        lockedOfScenes.second++;
    }
    return lockedOfScenes;
}

}

TEST(HalfCameraLock, ThirtyFpsLocksOnEveryScene)
{
    CHECK_EQ(std::make_pair(26, 26), CountLocked("10"));
}

TEST(HalfCameraLock, AThreeVBlankSceneNowAndThenKeepsTheLock)
{
    const auto [locked, scenes] = CountLocked("10101010100");
    CHECK_EQ(scenes, locked);
}

TEST(HalfCameraLock, SixtyFpsNeverLocks)
{
    CHECK_EQ(0, CountLocked("1").first);
    CHECK_EQ(0, CountLocked("1111110").first);
}

TEST(HalfCameraLock, SlowerThanTwentyFpsNeverLocks)
{
    CHECK_EQ(0, CountLocked("1000").first);
    CHECK_EQ(0, CountLocked("0").first);
}

// CanSkipRender's side: the VBlank before any scene that locks has to look steady too
TEST(HalfCameraLock, TheVBlankBeforeALockedSceneIsSteady)
{
    using melonDS::HalfCamera;
    for (uint32_t history = 0; history < 1u << (HalfCamera::LockVBlanks - 1); history++)
    {
        if (HalfCamera::IsSwapRhythmSteady((history << 1) | 1, HalfCamera::LockVBlanks))
            CHECK(HalfCamera::IsSwapRhythmSteady(history, HalfCamera::LockVBlanks - 1));
    }
}

// CanUseScene's side: a scene that locks, or that comes before one, already has steady VBlanks up to MaxSwapVBlanks before the lock
TEST(HalfCameraLock, ASceneBeforeALockedSceneIsSteady)
{
    using melonDS::HalfCamera;
    for (uint32_t history = 1; history < 1u << HalfCamera::LockVBlanks; history += 2)
    {
        for (uint32_t vblanks = 0; vblanks <= HalfCamera::LockVBlanks; vblanks++)
        {
            const uint32_t next = vblanks == 0 ? history : (history << vblanks) | 1;
            if (!HalfCamera::IsSwapRhythmSteady(next, HalfCamera::LockVBlanks))
                continue;
            CHECK(vblanks <= HalfCamera::MaxSwapVBlanks);
            CHECK(HalfCamera::IsSwapRhythmSteady(history, HalfCamera::LockVBlanks - HalfCamera::MaxSwapVBlanks));
        }
    }
}

}
