// The app's save writer with the desktop's write of the file: a save is replaced whole, or the old one is kept
#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#endif
#include <unistd.h>

#include <algorithm>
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
#ifdef _WIN32
    // Windows can refuse to open a file for a moment while it's being replaced
    for (int tries = 0; !in.is_open() && _doserrno == ERROR_SHARING_VIOLATION && tries < 20; tries++)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        in.open(file, std::ios::binary);
    }
#endif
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

#ifdef _WIN32
// Another program that has [file] open for 50 ms and shares only [share] of it.
std::thread LockBriefly(const fs::path& file, DWORD share)
{
    HANDLE locker = CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
    if (locker == INVALID_HANDLE_VALUE)
        Fail(__FILE__, __LINE__, "the save can't be locked");
    return std::thread([locker]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CloseHandle(locker);
    });
}
#else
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

#ifndef _WIN32
// The system gives no thread, so only the end or a flush asked for writes.
TEST(SaveManager, withoutItsThreadTheLastSaveIsWrittenAtTheEnd)
{
    TestFolder folder("nothread");
    fs::path file = folder.Root / "a.sav";
    rlimit before {};
    CHECK(getrlimit(RLIMIT_NPROC, &before) == 0);
    const rlimit none {0, before.rlim_max};
    CHECK(setrlimit(RLIMIT_NPROC, &none) == 0);
    auto manager = std::make_unique<SaveManager>(PathToUtf8(file));
    CHECK(setrlimit(RLIMIT_NPROC, &before) == 0);
    Request(*manager, Save(1));
    CHECK(manager->IsPending());
    manager.reset();
    CHECK(ReadAll(file) == Save(1));
}
#endif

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

TEST(SaveManager, aLongSaveIsNeverHalfInTheFile)
{
    TestFolder folder("long-save");
    // saves in parts with quiet frames between them, all over the 480 frames of MAX_SAVE_FRAMES and 8 s
    struct Game
    {
        fs::path File;
        int Parts, Gap;
        SaveManager Manager;
        std::vector<u8> Data = Save(1);
    };
    std::vector<std::unique_ptr<Game>> games;
    for (auto [parts, gap] : {std::pair(66, 10), std::pair(32, 20), std::pair(40, 16), std::pair(10, 60)})
    {
        fs::path file = folder.Root / (std::to_string(gap) + ".sav");
        WriteAll(file, Save(1));
        games.emplace_back(new Game {file, parts, gap, SaveManager(PathToUtf8(file))});
    }
    const std::vector<u8> old = Save(1), whole = Save(2);
    auto start = std::chrono::steady_clock::now();
    // 60 frames a second, until the normal wait of the longest is over
    for (int frame = 0; frame < 810; frame++)
    {
        for (auto& game : games)
        {
            int part = frame / game->Gap;
            if (frame % game->Gap == 0 && part < game->Parts)
            {
                size_t from = SAVE_SIZE * part / game->Parts, to = SAVE_SIZE * (part + 1) / game->Parts;
                std::copy(whole.begin() + from, whole.begin() + to, game->Data.begin() + from);
                game->Manager.RequestFlush(game->Data.data(), (u32)SAVE_SIZE, (u32)from, (u32)(to - from));
            }
            game->Manager.CheckFlush();
            if (frame % 5 != 0)
                continue;
            std::vector<u8> file = ReadAll(game->File);
            CHECK(file == whole || file == old);
        }
        std::this_thread::sleep_until(start + std::chrono::microseconds(16667 * (frame + 1)));
    }
    for (auto& game : games)
        CHECK(ReadAll(game->File) == whole);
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

TEST(SaveManager, aSaveThatIsOpenElsewhereForAMomentIsReplaced)
{
    TestFolder folder("open-briefly");
    fs::path file = folder.Root / "a.sav", old = folder.Root / "old.sav";
    WriteAll(file, Save(1));
    // a second name of the old file, which a write in place would change too
    CHECK(CreateHardLinkW(old.c_str(), file.c_str(), nullptr));
    HANDLE reader = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    std::thread closer([&]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CloseHandle(reader);
    });
    bool wrote = WriteSave(file, Save(2));
    closer.join();
    CHECK(reader != INVALID_HANDLE_VALUE);
    CHECK(wrote);
    CHECK(ReadAll(file) == Save(2));
    CHECK(ReadAll(old) == Save(1));
}

// at a shutdown of Windows nothing asks or tries again after the save's writer goes
TEST(SaveManager, theLastSaveWaitsForAProgramThatLocksTheFile)
{
    TestFolder folder("locked-at-end");
    fs::path file = folder.Root / "a.sav";
    for (DWORD share : {(DWORD)FILE_SHARE_READ, (DWORD)0})
    {
        WriteAll(file, Save(1));
        std::thread closer;
        {
            SaveManager manager(PathToUtf8(file));
            Request(manager, Save(2));
            closer = LockBriefly(file, share);
        }
        closer.join();
        CHECK(ReadAll(file) == Save(2));
        CHECK(FileCount(folder.Root) == 1);
    }
}

TEST(SaveManager, aSaveThatStaysLockedIsKeptWhole)
{
    TestFolder folder("locked");
    fs::path file = folder.Root / "a.sav";
    WriteAll(file, Save(1));
    SaveManager manager(PathToUtf8(file));
    Request(manager, Save(2));
    HANDLE locker = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    bool wrote = manager.FlushSecondaryBuffer(), hasFailed = manager.HasFailed(), isPending = manager.IsPending();
    std::vector<u8> kept = ReadAll(file);
    CloseHandle(locker);
    CHECK(locker != INVALID_HANDLE_VALUE);
    CHECK(!wrote && hasFailed && isPending);
    CHECK(kept == Save(1));
    CHECK(FileCount(folder.Root) == 1);
}

TEST(SaveManager, aReadOnlySaveIsKeptWhenItWasLockedToo)
{
    // (for a file on a share Windows says that it's locked before it looks at the permissions)
    for (bool isNetwork : {false, true})
    {
        TestFolder folder("read-only-locked");
        fs::path root = isNetwork ? ByNetwork(folder.Root) : folder.Root, file = root / "a.sav";
        if (root.empty())
            return;
        WriteAll(file, Save(1));
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
        std::thread closer = LockBriefly(file, FILE_SHARE_READ);
        bool wroteAttribute = WriteSave(file, Save(2));
        closer.join();
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
        CHECK(!wroteAttribute);
        CHECK(ReadAll(file) == Save(1));

        // everyone may do all but write to it, so the folder would let a rename replace it
        PSECURITY_DESCRIPTOR rights = nullptr;
        CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(D;;0x2;;;WD)(A;;FA;;;WD)", SDDL_REVISION_1, &rights, nullptr));
        bool hasRights = SetFileSecurityW(file.c_str(), DACL_SECURITY_INFORMATION, rights);
        LocalFree(rights);
        CHECK(hasRights);
        closer = LockBriefly(file, FILE_SHARE_READ);
        bool wroteDenied = WriteSave(file, Save(2));
        closer.join();
        CHECK(!wroteDenied);
        CHECK(ReadAll(file) == Save(1));
        CHECK(FileCount(folder.Root) == 1);
    }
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
