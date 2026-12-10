// RA badge and icon cache on disk, downloaded by two workers; a failed URL is not retried this run.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "Http.h"

namespace Frontend
{

class BadgeCache
{
public:
    BadgeCache() = default;
    ~BadgeCache();
    BadgeCache(const BadgeCache&) = delete;
    BadgeCache& operator=(const BadgeCache&) = delete;

    // [mediaDir]: <profile>\media; the workers start (with [userAgent] for their requests)
    void Open(const std::filesystem::path& mediaDir, const std::string& userAgent);
    // the downloads in flight cancelled and the workers stopped
    void Close();

    // The image at [url] once on disk, else null (for good after a failure); valid until the next File() or Close().
    const std::string* File(const std::string& url, uint32_t gameId = 0);
    // Forgets everything after Clear downloaded art, so images are fetched again; any thread.
    void Clear();
    // images asked for and not on disk or failed yet
    bool Pending();

private:
    enum class State { Queued, Ready, Failed };
    struct Entry
    {
        State Is = State::Queued;
        uint32_t GameId = 0;
        std::string Path; // set before Is becomes Ready, then never changed
    };

    void WorkerLoop(int index);
    // [url]'s file: the library's icon, the cache's copy, or a download; empty when there's none
    std::string Resolve(const std::string& url, uint32_t gameId, int index, uint64_t generation);

    std::filesystem::path MediaDir;
    std::unique_ptr<Http::Client> Http_;
    std::mutex Lock;
    std::condition_variable Wake;
    std::unordered_map<std::string, Entry> Entries; // by URL, under Lock
    std::deque<std::string> Queue;                  // URLs to resolve, under Lock
    int Busy = 0;                                   // workers resolving one, under Lock
    bool Stopping = false;
    bool ClearPending = false;                      // Clear() asked; File() drops the entries, under Lock
    // bumped by Clear() (under Lock and WriteLock); a worker saves only while it's the one its job started with, under WriteLock
    std::atomic<uint64_t> Generation = 0;
    std::mutex WriteLock;
    std::vector<std::thread> Workers;
};

}
