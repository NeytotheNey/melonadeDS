// What the Metadata*.cpp files share: the limits, small text helpers and the download loop; private to those files.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <string>
#include <thread>
#include <vector>

#include "MetadataSync.h"
#include "RomFile.h"

namespace Frontend
{

// RetroAchievements' consoles, each with the system whose games it lists
struct HashConsole { int Id; RomSystem System; };
constexpr HashConsole kHashConsoles[] = {{18, RomSystem::Ds}, {78, RomSystem::Ds}, {5, RomSystem::Gba}};
constexpr int64_t kDayMs = 24ll * 60 * 60 * 1000;
// the app's MIN_AGE_TO_REFETCH: a manual refresh fetches again what's older than this
constexpr int64_t kRefreshAgeMs = 14 * kDayMs;
constexpr int kGamesPerBatch = 20;
constexpr int kMaxConcurrentDownloads = 2;
constexpr int kMaxConsecutiveArtFailures = 3;
constexpr int kMaxConsecutiveNotFounds = 3;
// libretro: this many missing images in a row with none found this run, and it stops (a blanket 404 mustn't mark the whole library)
constexpr int kMaxLibretroMissingInARow = 10;
// Retry after 1, 2, 4, ... minutes, about 4 hours in all; at most 9 runs, as the app's MAX_RUN_ATTEMPTS.
constexpr int kMaxRunAttempts = 9;
constexpr int64_t kControlGameId = 1;

int64_t NowMs();
std::string Lower(std::string text);
std::string Trim(const std::string& text);

const char* const kLibretroKinds[] = {"box", "title"};
const char* const kLibretroFolders[] = {"Named_Boxarts", "Named_Titles"};

// runs [work] on each of [items], two at a time
template <typename T, typename F> void TwoAtATime(const std::vector<T>& items, F work)
{
    std::atomic<size_t> next = 0;
    auto loop = [&]
    {
        for (size_t i; (i = next++) < items.size();)
        {
            try
            {
                work(items[i]);
            }
            catch (const std::exception& e)
            {
                fprintf(stderr, "metadata: a download failed: %s\n", e.what());
            }
        }
    };
    std::vector<std::thread> threads;
    for (int t = 1; t < kMaxConcurrentDownloads; t++)
        threads.emplace_back(loop);
    loop();
    for (std::thread& t : threads)
        t.join();
}

// API_GetGame's answer, as the app's RAWebApi gives it
struct MetadataSync::GameResult
{
    enum Kind { Ok, NotFound, InvalidKey, RateLimited, Network, Unexpected, Malformed, HttpError, Cancelled } Type = Network;
    int Code = 0;
    RaGameRow Row;
};

}
