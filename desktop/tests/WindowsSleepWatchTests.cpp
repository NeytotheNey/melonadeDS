// The sleep watch on Windows: the power messages sent to its window, as the system sends them
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include <windows.h>

#include "SleepWatch.h"
#include "Test.h"

using namespace Frontend;
using Clock = std::chrono::steady_clock;

namespace Tests
{

namespace
{

// false in Wine without a display, where no program can make a window
bool CanMakeWindows()
{
    HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    if (!window)
        printf("skipped a test: no window can be made here\n");
    else
        DestroyWindow(window);
    return window != nullptr;
}

// a watch whose hooks count their calls, and its window
struct TestWatch
{
    std::atomic_int Sleeps = 0, Wakes = 0, SessionEnds = 0;
    std::atomic_bool IsReady = true;
    SleepWatch Watch;
    HWND Window = nullptr;

    TestWatch()
    {
        Watch.Start({[this] { Sleeps++; }, [this] { return IsReady.load(); }, [this] { Wakes++; }, [this] { SessionEnds++; }});
        for (auto start = Clock::now(); !Window && Clock::now() - start < std::chrono::seconds(10); Sleep(5))
            Window = FindOwnWindow();
    }
    // a melonadeDS that runs meanwhile has one too
    static HWND FindOwnWindow()
    {
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, SleepWatch::WINDOW_CLASS, nullptr));)
        {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (process == GetCurrentProcessId())
                return window;
        }
        return nullptr;
    }
    // returns once the watch has answered, which is when the system goes on to sleep
    void Send(WPARAM event) const { SendMessageW(Window, WM_POWERBROADCAST, event, 0); }
};

}

TEST(SleepWatch, theSuspendMessageIsAnsweredOnceTheGameIsReady)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    test.IsReady = false;
    std::thread game([&]
    {
        while (test.Sleeps == 0)
            Sleep(1);
        Sleep(200);
        test.IsReady = true;
    });
    test.Send(PBT_APMSUSPEND);
    bool isReady = test.IsReady;
    game.join();
    CHECK(isReady);
    CHECK_EQ(1, test.Sleeps.load());
    // a wake by the player brings both
    test.Send(PBT_APMRESUMEAUTOMATIC);
    test.Send(PBT_APMRESUMESUSPEND);
    CHECK_EQ(1, test.Wakes.load());
    test.Send(PBT_APMSUSPEND);
    CHECK_EQ(2, test.Sleeps.load());
}

TEST(SleepWatch, aRepeatedSuspendAndAResumeWithoutOneDoNothing)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    test.Send(PBT_APMRESUMEAUTOMATIC);
    test.Send(PBT_APMPOWERSTATUSCHANGE);
    CHECK_EQ(0, test.Wakes.load());
    CHECK_EQ(0, test.Sleeps.load());
    test.Send(PBT_APMSUSPEND);
    test.Send(PBT_APMSUSPEND);
    CHECK_EQ(1, test.Sleeps.load());
}

TEST(SleepWatch, theAnswerComesWithinWindowsTwoSeconds)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    test.IsReady = false;
    auto start = Clock::now();
    test.Send(PBT_APMSUSPEND);
    auto held = Clock::now() - start;
    CHECK(held >= std::chrono::milliseconds(1950) && held < std::chrono::milliseconds(2400));
}

TEST(SleepWatch, aStopDuringASuspendEndsTheHold)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    test.IsReady = false;
    PostMessageW(test.Window, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
    while (test.Sleeps == 0)
        Sleep(1);
    auto start = Clock::now();
    test.Watch.Stop();
    CHECK(Clock::now() - start < std::chrono::seconds(1));
    CHECK(TestWatch::FindOwnWindow() == nullptr);
}

TEST(SleepWatch, aShutdownIsAnsweredOnceTheAppIsDone)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    CHECK(SendMessageW(test.Window, WM_QUERYENDSESSION, 0, 0) == TRUE);
    CHECK_EQ(0, test.SessionEnds.load());
    std::atomic_bool isDone = false;
    std::thread app([&]
    {
        while (test.SessionEnds == 0)
            Sleep(1);
        Sleep(200);
        isDone = true;
        test.Watch.Stop();
    });
    SendMessageW(test.Window, WM_ENDSESSION, TRUE, 0);
    bool wasDone = isDone;
    app.join();
    CHECK(wasDone);
    CHECK_EQ(1, test.SessionEnds.load());
    CHECK_EQ(0, test.Sleeps.load());
}

TEST(SleepWatch, aShutdownWaitsForNoAppThatHangs)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    auto start = Clock::now();
    SendMessageW(test.Window, WM_ENDSESSION, TRUE, 0);
    auto held = Clock::now() - start;
    CHECK(held >= std::chrono::milliseconds(4500) && held < std::chrono::milliseconds(4950));
}

TEST(SleepWatch, aShutdownCalledOffChangesNothing)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    CHECK(SendMessageW(test.Window, WM_QUERYENDSESSION, 0, 0) == TRUE);
    SendMessageW(test.Window, WM_ENDSESSION, FALSE, 0);
    CHECK_EQ(0, test.SessionEnds.load());
    test.Send(PBT_APMSUSPEND);
    CHECK_EQ(1, test.Sleeps.load());
}

TEST(SleepWatch, aCloseOfEveryWindowLeavesTheWatch)
{
    if (!CanMakeWindows())
        return;
    TestWatch test;
    CHECK(test.Window != nullptr);
    SendMessageW(test.Window, WM_CLOSE, 0, 0);
    test.Send(PBT_APMSUSPEND);
    CHECK_EQ(1, test.Sleeps.load());
}

}
