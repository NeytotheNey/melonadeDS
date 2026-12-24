// Host test for the core's GPU3D_PolygonSort.h; it is not part of the Gradle build and exits 1 if a check fails.
// g++ -std=c++20 -O2 -Wall -Wextra -I../melonDS-android-lib/src src/test/cpp/PolygonSortTest.cpp -o polygon-sort-test && ./polygon-sort-test

#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>
#include "GPU3D_PolygonSort.h"

using namespace melonDS;

static int failures = 0;

#define CHECK(condition) \
    do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// the entries get their positions as values, so a wrong order of equal keys shows
static bool sortsLikeStableSort(const std::vector<u32>& keys)
{
    std::vector<u64> entries;
    for (u32 key : keys)
        entries.push_back(((u64)key << 32) | entries.size());
    std::vector<u64> expected = entries;
    std::stable_sort(expected.begin(), expected.end(), [](u64 a, u64 b) { return (a >> 32) < (b >> 32); });

    std::vector<u64> scratch(entries.size());
    const u64* sorted = SortPolygonEntries(entries.data(), scratch.data(), (u32)entries.size());
    return std::equal(expected.begin(), expected.end(), sorted);
}

int main()
{
    CHECK(sortsLikeStableSort({}));
    CHECK(sortsLikeStableSort({ 0xC000 }));
    CHECK(sortsLikeStableSort({ 0xC000, 0xC000, 0xC000 }));
    CHECK(sortsLikeStableSort({ 0x1C010, 0xC010, 0x1C010, 0xC010, 0xBF10, 0xC00F, 0xC010 }));
    CHECK(sortsLikeStableSort({ 0xFFFFFFFF, 0, 0x80000000, 0x7FFFFFFF, 0, 0xFFFFFFFF }));

    std::mt19937 random(1);
    for (u32 count : { 2u, 100u, 2048u, 4096u })
    {
        for (u32 numKeys : { 2u, 50u, 0x20000u, 0xFFFFFFFFu })
        {
            std::vector<u32> keys(count);
            for (u32& key : keys)
                key = random() % numKeys;
            CHECK(sortsLikeStableSort(keys));
        }
    }

    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
