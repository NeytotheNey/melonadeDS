// The library and the metadata sync while a worker is stuck in the file system (a FIFO nobody writes to, as an offline share)
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "FileUtil.h"
#include "Library.h"
#include "MetadataSync.h"
#include "RomFile.h"
#include "Test.h"
#include "TestLinks.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

constexpr std::chrono::milliseconds LIMIT(50);

#ifndef _WIN32
// the share answering again: whoever opens the FIFO from now on, or waits for it already, goes on
class FifoWriter
{
public:
    explicit FifoWriter(const fs::path& file) : Fd(open(file.c_str(), O_RDWR | O_CLOEXEC)) {}
    ~FifoWriter() { close(Fd); }
    FifoWriter(const FifoWriter&) = delete;

private:
    int Fd;
};

// closes [closing] on a thread of its own, so a close without a limit fails the test instead of hanging it; [wake] lets the worker go on
template <class Closing>
bool CloseReturns(Closing& closing, bool& ended, const std::function<void()>& wake)
{
    std::future<bool> close = std::async(std::launch::async, [&] { return closing.Close(LIMIT); });
    bool returned = close.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    if (!returned)
        wake();
    ended = close.get();
    return returned;
}
#endif

// a ROM of zeros on a share that stops answering at the second read, rc_hash's first, until Answer
class StuckRom : public RomData
{
public:
    size_t Read(uint64_t offset, void* out, size_t size) override
    {
        if (++Reads == 2)
        {
            Reading.set_value();
            Answered.wait();
        }
        size_t left = offset < Size() ? (size_t)(Size() - offset) : 0;
        size_t got = std::min(size, left);
        memset(out, 0, got);
        return got;
    }
    uint64_t Size() const override { return 0x4000; }
    std::promise<void> Reading, Answer;

private:
    int Reads = 0;
    std::future<void> Answered = Answer.get_future();
};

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

#ifndef _WIN32
TEST(LibraryClose, aStuckWorkerIsLeftBehindAndMayWakeAfterwards)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-library");
    fs::path file = root / "roms" / "a.zip";
    bool made = mkfifo(file.c_str(), 0600) == 0;
    bool stuck = false, returned = false, ended = true, answered = false;
    if (made)
    {
        std::optional<FifoWriter> writer;
        Library library;
        library.PostToUi = [&](std::function<void()> task) { task(); };
        library.Open(root / "profile", 1);
        library.Prepare(file.native(), [&](const std::string&, const std::string&) { answered = true; });
        stuck = WaitFor([&] { return !library.GetProgress().PreparingName.empty(); });
        returned = CloseReturns(library, ended, [&] { writer.emplace(file); });
        // the worker goes on with the library closed, and the destructor waits for it
        if (!writer)
            writer.emplace(file);
    }
    fs::remove_all(root, error);
    CHECK(made);
    CHECK(stuck);
    CHECK(returned);
    CHECK(!ended);
    CHECK(answered);
}

TEST(LibraryClose, aCancelledUnpackIsDroppedBehindAStuckOne)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-cancel-unpack");
    fs::path file = root / "roms" / "a.zip";
    bool made = mkfifo(file.c_str(), 0600) == 0;
    bool stuck = false, isIdle = false;
    std::atomic<int> answered = 0, dropped = 0;
    if (made)
    {
        Library library;
        library.PostToUi = [&](std::function<void()> task) { task(); };
        library.Open(root / "profile", 1);
        library.Prepare(file.native(), [&](const std::string& unpacked, const std::string&) { answered += unpacked.empty(); });
        stuck = WaitFor([&] { return !library.GetProgress().PreparingName.empty(); });
        library.Prepare((root / "roms" / "b.zip").native(), [&](const std::string&, const std::string&) { dropped++; });
        library.CancelPrepares();
        FifoWriter writer(file);
        isIdle = WaitFor([&] { return !library.Busy(); });
    }
    fs::remove_all(root, error);
    CHECK(made);
    CHECK(stuck);
    CHECK(isIdle);
    CHECK_EQ(1, answered.load());
    CHECK_EQ(0, dropped.load());
}

TEST(LibraryClose, aStuckHashingIsLeftBehindAndMayWakeAfterwards)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-metadata");
    fs::path file = root / "roms" / "a.nds";
    // a header of zeros reads as a ROM with no banner
    std::ofstream(file, std::ios::binary) << std::string(0x4000, '\0');
    bool scanned = false, made = false, stuck = false, returned = false, syncEnded = true, scanEnded = false;
    {
        std::optional<FifoWriter> writer;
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
            returned = CloseReturns(metadata, syncEnded, [&] { writer.emplace(file); });
            scanEnded = library.Close(LIMIT);
            if (!writer)
                writer.emplace(file);
        }
    }
    fs::remove_all(root, error);
    CHECK(scanned);
    CHECK(made);
    CHECK(stuck);
    CHECK(returned);
    CHECK(!syncEnded);
    CHECK(scanEnded);
}
#endif

TEST(LibraryClose, anArtClearIsFinishedWhateverTheLimit)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-clear");
    fs::path image = root / "profile" / "media" / "ra" / "1" / "icon.png";
    fs::create_directories(image.parent_path(), error);
    std::ofstream(image, std::ios::binary) << "image";
    bool cleared = false, ended = false, imageLeft = true;
    {
        Library library;
        MetadataSync metadata;
        metadata.OnArtCleared = [&]
        {
            std::this_thread::sleep_for(LIMIT * 3);
            cleared = true;
        };
        library.Open(root / "profile", 1);
        MetadataSync::Config config;
        config.NoSync = true;
        metadata.Open(library, config, "", false);
        metadata.ClearArt();
        ended = metadata.Close(LIMIT) && cleared;
        imageLeft = fs::exists(image, error);
    }
    fs::remove_all(root, error);
    CHECK(ended);
    CHECK(!imageLeft);
}

// art kept elsewhere: the clear takes the link, as Linux always did
TEST(LibraryClose, anArtClearLeavesTheFilesBehindALink)
{
    std::error_code error;
    fs::path root = MakeRoot("melonade-tests-close-clear-link");
    std::ofstream(root / "roms" / "icon.png", std::ios::binary) << "image";
    if (!MakeLink(root / "roms", root / "profile" / "media", true))
        return;
    {
        Library library;
        MetadataSync metadata;
        library.Open(root / "profile", 1);
        MetadataSync::Config config;
        config.NoSync = true;
        metadata.Open(library, config, "", false);
        metadata.ClearArt();
        (void)metadata.Close();
    }
    bool isLinkGone = IsMissing(root / "profile" / "media"), isImageLeft = fs::exists(root / "roms" / "icon.png", error);
    RemoveTree(root, error);
    CHECK(isLinkGone);
    CHECK(isImageLeft);
}

// a game booted while the scan is stuck in a ROM's read is hashed without waiting for it
TEST(LibraryClose, aRomIsHashedWhileAnotherOnesReadIsStuck)
{
    std::error_code error;
    fs::path file = fs::temp_directory_path(error) / "melonade-tests-hash.nds";
    std::ofstream(file, std::ios::binary) << std::string(0x4000, '\0');
    StuckRom stuckRom;
    std::future<void> reading = stuckRom.Reading.get_future();
    auto hashOf = [](RomData* data)
    {
        RomInfo info;
        return data && ReadRomInfo(*data, RomSystem::Ds, 1, info) ? info.RaHash : std::string();
    };
    std::future<std::string> stuck = std::async(std::launch::async, [&] { return hashOf(&stuckRom); });
    reading.wait();
    std::future<std::string> hashed = std::async(std::launch::async, [&] { return hashOf(OpenRomFile(file).get()); });
    bool returned = hashed.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    stuckRom.Answer.set_value();
    std::string stuckHash = stuck.get(), hash = hashed.get();
    fs::remove(file, error);
    CHECK(returned);
    CHECK(stuckHash == hash);
    CHECK(hash == "bf1c4ad4c82e1018e1ec9d530c5a804b");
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
