// The app's save writer with the desktop's write of the file: a save is replaced whole, or the old one is kept
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#endif
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "FileUtil.h"
#include "SaveManager.h"
#include "Settings.h"
#include "Test.h"
#include "TestLinks.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace Tests
{

namespace
{

constexpr size_t SAVE_SIZE = 128 * 1024;

// A folder of the test's own, gone at its end
struct TestFolder
{
    explicit TestFolder(const char* name) : Root(fs::temp_directory_path() / (std::string("melonade-tests-save-") + name))
    {
        std::error_code error;
        RemoveTree(Root, error);
        fs::create_directories(Root);
    }
    ~TestFolder()
    {
        std::error_code error;
        fs::permissions(Root, fs::perms::owner_all, error);
        RemoveTree(Root, error);
    }
    fs::path Root;
};

std::vector<u8> Save(u8 seed)
{
    std::vector<u8> data(SAVE_SIZE);
    for (size_t i = 0; i < data.size(); i++)
        data[i] = (u8)(i * 7 + i / 251 + seed);
    return data;
}

std::vector<u8> ReadAll(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void WriteAll(const fs::path& file, const std::vector<u8>& data)
{
    std::ofstream(file, std::ios::binary).write((const char*)data.data(), (std::streamsize)data.size());
}

void Request(SaveManager& manager, const std::vector<u8>& data)
{
    manager.RequestFlush(data.data(), (u32)data.size(), 0, (u32)data.size());
    manager.CheckFlush();
}

bool WriteSave(const fs::path& file, const std::vector<u8>& data)
{
    SaveManager manager(PathToUtf8(file));
    Request(manager, data);
    return manager.FlushSecondaryBuffer();
}

void RunQuietFrames(SaveManager& manager, int count)
{
    for (int i = 0; i < count; i++)
        manager.CheckFlush();
}

// A save made now waits the longest, as the writer counts whole seconds.
void WaitForNewSecond()
{
    auto now = std::chrono::system_clock::now();
    std::this_thread::sleep_until(std::chrono::floor<std::chrono::seconds>(now) + std::chrono::milliseconds(1010));
}

size_t FileCount(const fs::path& folder)
{
    return (size_t)std::distance(fs::directory_iterator(folder), fs::directory_iterator());
}

#ifndef _WIN32
fs::path TempFile(const fs::path& file)
{
    return file.string() + "." + std::to_string(getpid()) + ".tmp";
}
#endif

}

TEST(SaveManager, aSaveHasTheExactBytes)
{
    TestFolder folder("bytes");
    fs::path file = folder.Root / PathFromUtf8("Pok\xC3\xA9mon.sav");
    CHECK(WriteSave(file, Save(1)));
    CHECK(ReadAll(file) == Save(1));
    CHECK(WriteSave(file, Save(2)));
    CHECK(ReadAll(file) == Save(2));
    CHECK(FileCount(folder.Root) == 1);
}

TEST(SaveManager, theLastSaveIsWrittenAtTheEnd)
{
    TestFolder folder("end");
    fs::path file = folder.Root / "a.sav";
    {
        SaveManager manager(PathToUtf8(file));
        Request(manager, Save(1));
    }
    CHECK(ReadAll(file) == Save(1));
}

TEST(SaveManager, aLinkStaysALink)
{
    TestFolder folder("link");
    fs::create_directories(folder.Root / "real");
    fs::path real = folder.Root / "real" / "a.sav", link = folder.Root / "a.sav";
    WriteAll(real, Save(1));
    if (!MakeLink(real, link))
        return;
    CHECK(WriteSave(link, Save(2)));
    CHECK(IsLink(link));
    CHECK(ReadAll(real) == Save(2));
    CHECK(FileCount(folder.Root / "real") == 1);
}

TEST(SaveManager, aFolderThatIsGoneIsNotMadeAgain)
{
    TestFolder folder("gone");
    fs::path file = folder.Root / "drive" / "a.sav";
    fs::create_directories(folder.Root / "drive");
    SaveManager manager(PathToUtf8(file));
    Request(manager, Save(1));
    fs::remove_all(folder.Root / "drive");
    CHECK(!manager.FlushSecondaryBuffer());
    CHECK(manager.IsPending());
    CHECK(!fs::exists(folder.Root / "drive"));
    fs::create_directories(folder.Root / "drive");
    CHECK(manager.FlushSecondaryBuffer());
    CHECK(ReadAll(file) == Save(1));
}

TEST(SaveManager, aReadOnlySaveIsKept)
{
#ifndef _WIN32
    if (geteuid() == 0)
        return;
#endif
    TestFolder folder("read-only");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    fs::permissions(file, fs::perms::owner_read);
    bool wrote = WriteSave(file, Save(2));
    std::vector<u8> kept = ReadAll(file);
    fs::permissions(file, fs::perms::owner_all);
    CHECK(!wrote);
    CHECK(kept == Save(1));
    CHECK(FileCount(folder.Root) == 1);
}

TEST(SaveManager, aNameWithNoRoomForTheTempFilesIsWritten)
{
    TestFolder folder("long");
    fs::path file = folder.Root / (std::string(251, 'x') + ".sav");
    WriteAll(file, Save(1));
    // (Windows without long paths can't have this file)
    if (!fs::exists(file))
        return;
    CHECK(WriteSave(file, Save(2)));
    CHECK(ReadAll(file) == Save(2));
}

TEST(SaveManager, aSaveThatCannotBeReadIsNoEmptySave)
{
    TestFolder folder("read");
    std::unique_ptr<u8[]> data;
    u32 length = 1;
    fs::path file = folder.Root / "a.sav";
    CHECK(!SaveManager::Read(PathToUtf8(file), data, length));
    WriteAll(file, {});
    CHECK(SaveManager::Read(PathToUtf8(file), data, length));
    CHECK(length == 0);
    WriteAll(file, Save(1));
    CHECK(SaveManager::Read(PathToUtf8(file), data, length));
    CHECK(std::vector<u8>(data.get(), data.get() + length) == Save(1));
    CHECK(!SaveManager::Read(PathToUtf8(folder.Root), data, length));
#ifdef _WIN32
    // a program that has a part of the save locked, which only a read of that part notices
    HANDLE locker = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(LockFile(locker, 4096, 0, 16, 0));
    // (Wine reads over the lock; a read through the stream, as ReadAll's iterators throw at an error)
    std::vector<char> bytes(SAVE_SIZE);
    bool isLockIgnored = std::ifstream(file, std::ios::binary).read(bytes.data(), (std::streamsize)bytes.size()).good();
    bool wasRead = SaveManager::Read(PathToUtf8(file), data, length);
    CloseHandle(locker);
    if (isLockIgnored)
        printf("skipped a test: this Windows reads over a lock\n");
    CHECK(wasRead == isLockIgnored);
    // and no handle is left behind that keeps the save from being replaced
    fs::remove(file);
    CHECK(!fs::exists(file));
#else
    // a kernel file that says it has 4096 bytes and gives fewer
    if (fs::exists("/sys/devices/system/cpu/online"))
        CHECK(!SaveManager::Read("/sys/devices/system/cpu/online", data, length));
#endif
}

TEST(SaveManager, aSaveEndsWithFifteenQuietFrames)
{
    TestFolder folder("quiet");
    SaveManager manager(PathToUtf8(folder.Root / "a.sav"));
    RunQuietFrames(manager, 3);
    CHECK(!manager.IsChanging());
    Request(manager, Save(1));
    CHECK(manager.IsChanging());
    RunQuietFrames(manager, 14);
    CHECK(manager.IsChanging());
    // a change before the fifteenth: the same save goes on
    Request(manager, Save(2));
    RunQuietFrames(manager, 14);
    CHECK(manager.IsChanging());
    RunQuietFrames(manager, 1);
    CHECK(!manager.IsChanging());
}

TEST(SaveManager, aGameThatWritesAllTheTimeIsNotSaving)
{
    TestFolder folder("constant");
    SaveManager manager(PathToUtf8(folder.Root / "a.sav"));
    for (int i = 0; i < 480; i++)
        manager.CountFrame(true);
    CHECK(manager.IsChanging());
    manager.CountFrame(true);
    CHECK(!manager.IsChanging());
    // not even once more after a pause that's too short
    RunQuietFrames(manager, 14);
    Request(manager, Save(1));
    CHECK(!manager.IsChanging());
    // quiet for once, so the next change is a save again
    RunQuietFrames(manager, 15);
    Request(manager, Save(2));
    CHECK(manager.IsChanging());
}

TEST(SaveManager, aGameThatWritesAllTheTimeIsWrittenNowAndThen)
{
    TestFolder folder("overdue");
    // a change every frame, one every 20 frames, whose pauses are too short for the normal wait, and one every frame while the saves are held
    struct Game
    {
        fs::path File;
        int Period;
        SaveManager Manager;
        int Writes = 0;
        std::vector<u8> Last = Save(0);
    };
    std::vector<std::unique_ptr<Game>> games;
    for (auto [name, period] : {std::pair("each.sav", 1), std::pair("some.sav", 20), std::pair("held.sav", 1)})
    {
        WriteAll(folder.Root / name, Save(0));
        games.emplace_back(new Game {folder.Root / name, period, SaveManager(PathToUtf8(folder.Root / name))});
    }
    games[2]->Manager.SetHeld(true);
    auto start = std::chrono::steady_clock::now();
    // 100 frames a second for 9 s, so by the frames alone it would be two or more writes
    for (int frame = 0; frame < 900; frame++)
    {
        for (auto& game : games)
        {
            if (frame % game->Period == 0)
                Request(game->Manager, Save((u8)(1 + frame / game->Period % 250)));
            else
                game->Manager.CheckFlush();
            if (frame % 10 != 0 || ReadAll(game->File) == game->Last)
                continue;
            game->Writes++;
            game->Last = ReadAll(game->File);
            CHECK(std::chrono::steady_clock::now() - start >= std::chrono::seconds(8));
            CHECK(game->Last == Save(game->Last[0]));
        }
        std::this_thread::sleep_until(start + std::chrono::milliseconds(10 * (frame + 1)));
    }
    CHECK_EQ(1, games[0]->Writes);
    CHECK_EQ(1, games[1]->Writes);
    CHECK_EQ(0, games[2]->Writes);
}

TEST(SaveManager, aLongWaitCutsNoSaveInTwo)
{
    TestFolder folder("overdue-save");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(0));
    SaveManager manager(PathToUtf8(file));
    auto start = std::chrono::steady_clock::now();
    auto runFrame = [&, frame = 0](int seed) mutable
    {
        if (seed >= 0)
            Request(manager, Save((u8)seed));
        else
            manager.CheckFlush();
        std::this_thread::sleep_until(start + std::chrono::milliseconds(10 * ++frame));
    };
    // small saves for 7.8 s, then a long one that's still going on when the wait is over
    for (int frame = 0; frame < 780; frame++)
        runFrame(frame % 20 == 0 ? 1 : -1);
    for (int frame = 0; frame < 200; frame++)
        runFrame(frame % 5 == 0 ? 2 : -1);
    CHECK(ReadAll(file) == Save(0));
    // its last part, and the quiet that ends it
    runFrame(3);
    for (int frame = 0; frame < 40; frame++)
        runFrame(-1);
    CHECK(ReadAll(file) == Save(3));
}

TEST(SaveManager, aHeldSaveWaits)
{
    TestFolder folder("held");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    SaveManager manager(PathToUtf8(file));
    manager.SetHeld(true);
    Request(manager, Save(2));
    // the writer thread starts a write two to three seconds after a save
    std::this_thread::sleep_for(std::chrono::milliseconds(3200));
    CHECK(manager.IsPending());
    CHECK(ReadAll(file) == Save(1));
    manager.SetHeld(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(3200));
    CHECK(!manager.IsPending());
    CHECK(ReadAll(file) == Save(2));
}

TEST(SaveManager, aHurriedSaveIsWrittenBeforeTheSleep)
{
    TestFolder folder("hurried");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    SaveManager manager(PathToUtf8(file));
    WaitForNewSecond();
    Request(manager, Save(2));
    manager.SetHurried();
    // the game still writes: what it has until now may be half a save
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    Request(manager, Save(3));
    std::this_thread::sleep_for(std::chrono::milliseconds(650));
    CHECK(ReadAll(file) == Save(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    CHECK(!manager.IsPending());
    CHECK(ReadAll(file) == Save(3));
}

TEST(SaveManager, aSaveLetGoIsNoLongerHurried)
{
    TestFolder folder("hurried-held");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    SaveManager manager(PathToUtf8(file));
    manager.SetHurried();
    manager.SetHeld(true);
    Request(manager, Save(2));
    WaitForNewSecond();
    manager.SetHeld(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(ReadAll(file) == Save(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    CHECK(ReadAll(file) == Save(2));
}

TEST(SaveManager, aSecondSleepWaitsForTheRestOfTheSaveToo)
{
    TestFolder folder("hurried-again");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    SaveManager manager(PathToUtf8(file));
    manager.SetHeld(true);
    Request(manager, Save(2));
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    // awake, and the game goes on with its save
    manager.SetHeld(false);
    manager.SetHurried();
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(ReadAll(file) == Save(1));
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    CHECK(ReadAll(file) == Save(2));
}

#ifdef _WIN32
// a backup tool or a virus scanner that has the save open
TEST(SaveManager, aSaveThatIsOpenElsewhereIsWritten)
{
    TestFolder folder("open");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    HANDLE reader = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    bool wrote = WriteSave(file, Save(2));
    CloseHandle(reader);
    CHECK(reader != INVALID_HANDLE_VALUE);
    CHECK(wrote);
    CHECK(ReadAll(file) == Save(2));
    CHECK(FileCount(folder.Root) == 1);
}
#else
TEST(SaveManager, aFullDiskKeepsTheOldSaveUntilThereIsRoom)
{
    TestFolder folder("full");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    // the temp file is /dev/full, whose writes fail with "no space left"
    fs::create_symlink("/dev/full", TempFile(file));
    SaveManager manager(PathToUtf8(file));
    Request(manager, Save(2));
    CHECK(!manager.HasFailed());
    CHECK(!manager.FlushSecondaryBuffer());
    CHECK(manager.HasFailed());
    CHECK(manager.IsPending());
    CHECK(ReadAll(file) == Save(1));
    CHECK(FileCount(folder.Root) == 1);
    CHECK(manager.FlushSecondaryBuffer());
    CHECK(!manager.IsPending());
    CHECK(!manager.HasFailed());
    CHECK(ReadAll(file) == Save(2));
}

TEST(SaveManager, aFolderThatTakesNoFileGetsTheSaveInPlace)
{
    if (geteuid() == 0)
        return;
    TestFolder folder("read-only-folder");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    fs::permissions(folder.Root, fs::perms::owner_read | fs::perms::owner_exec);
    CHECK(WriteSave(file, Save(2)));
    CHECK(ReadAll(file) == Save(2));
}

TEST(SaveManager, whoMayWriteTheSaveStays)
{
    TestFolder folder("permissions");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    fs::permissions(file, (fs::perms)0664);
    CHECK(WriteSave(file, Save(2)));
    CHECK(fs::status(file).permissions() == (fs::perms)0664);
}

TEST(SaveManager, aSaveDuringAWriteIsWrittenAfterIt)
{
    TestFolder folder("during");
    fs::path file = folder.Root / "a.sav";
    // a pipe holds the first write until the test reads it
    CHECK(mkfifo(file.c_str(), 0600) == 0);
    int pipe = open(file.c_str(), O_RDWR | O_CLOEXEC);
    CHECK(pipe >= 0);
    auto readSave = [&]
    {
        std::vector<u8> data(SAVE_SIZE);
        for (size_t done = 0; done < data.size();)
        {
            ssize_t count = read(pipe, data.data() + done, data.size() - done);
            if (count <= 0)
                return std::vector<u8>();
            done += (size_t)count;
        }
        return data;
    };
    std::vector<u8> first, second;
    bool wroteFirst = false, wroteSecond = false, wasPending;
    {
        SaveManager manager(PathToUtf8(file));
        Request(manager, Save(1));
        std::thread writer([&] { wroteFirst = manager.FlushSecondaryBuffer(); });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        Request(manager, Save(2));
        first = readSave();
        writer.join();
        wasPending = manager.IsPending();
        writer = std::thread([&] { wroteSecond = manager.FlushSecondaryBuffer(); });
        second = readSave();
        writer.join();
    }
    close(pipe);
    CHECK(wroteFirst);
    CHECK(first == Save(1));
    CHECK(wasPending);
    CHECK(wroteSecond);
    CHECK(second == Save(2));
}
#endif

}
