// Closing the library and the metadata sync while their worker is stuck in the file system (a FIFO nobody writes to, as an offline share)
#include <sys/stat.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

#include "Library.h"
#include "MetadataSync.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

constexpr std::chrono::milliseconds LIMIT(50);

// polls [condition] for at most five seconds
template <class Condition>
bool WaitFor(Condition condition)
{
    for (int i = 0; i < 5000 && !condition(); i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return condition();
}

fs::path MakeRoot(const char* name)
{
    std::error_code error;
    fs::path root = fs::temp_directory_path(error) / name;
    fs::remove_all(root, error);
    fs::create_directories(root / "profile", error);
    fs::create_directories(root / "roms", error);
    return root;
}

}

TEST(LibraryClose, aStuckWorkerIsLeftBehindAndMayWakeAfterwards)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-library");
    fs::path file = root / "roms" / "a.zip";
    bool made = mkfifo(file.c_str(), 0600) == 0;
    bool stuck = false, ended = true, answered = false;
    if (made)
    {
        Library library;
        library.PostToUi = [&](std::function<void()> task) { task(); };
        library.Open(root / "profile", 1);
        library.Prepare(file.native(), [&](const std::string&, const std::string&) { answered = true; });
        stuck = WaitFor([&] { return !library.GetProgress().PreparingName.empty(); });
        ended = library.Close(LIMIT);
        // the share answers again: the worker goes on, with the library closed, and the destructor waits for it
        std::ofstream(file, std::ios::binary).close();
    }
    fs::remove_all(root, error);
    CHECK(made);
    CHECK(stuck);
    CHECK(!ended);
    CHECK(answered);
}

TEST(LibraryClose, aStuckHashingIsLeftBehindAndMayWakeAfterwards)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-metadata");
    fs::path file = root / "roms" / "a.nds";
    // a header of zeros reads as a ROM with no banner
    std::ofstream(file, std::ios::binary) << std::string(0x4000, '\0');
    bool scanned = false, made = false, stuck = false, syncEnded = true, scanEnded = false;
    {
        Library library;
        MetadataSync metadata;
        library.SetFolders({(root / "roms").native()}, false);
        library.Open(root / "profile", 1);
        library.Rescan();
        scanned = WaitFor([&] { return !library.Busy(); }) && library.Entries()->size() == 1;
        fs::remove(file, error);
        made = mkfifo(file.c_str(), 0600) == 0;
        if (scanned && made)
        {
            MetadataSync::Config config;
            config.NoSync = true;
            metadata.Open(library, config, "", false);
            metadata.Request();
            stuck = WaitFor([&] { return !metadata.GetStatus().Activity.empty(); });
            syncEnded = metadata.Close(LIMIT);
            scanEnded = library.Close(LIMIT);
            std::ofstream(file, std::ios::binary).close();
        }
    }
    fs::remove_all(root, error);
    CHECK(scanned);
    CHECK(made);
    CHECK(stuck);
    CHECK(!syncEnded);
    CHECK(scanEnded);
}

TEST(LibraryClose, anIdleWorkerEndsWithoutTheWait)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-idle");
    bool ended = false;
    auto start = std::chrono::steady_clock::now();
    {
        Library library;
        library.Open(root / "profile", 1);
        start = std::chrono::steady_clock::now();
        ended = library.Close(std::chrono::seconds(5));
    }
    auto took = std::chrono::steady_clock::now() - start;
    fs::remove_all(root, error);
    CHECK(ended);
    CHECK(took < std::chrono::seconds(2));
}

}
