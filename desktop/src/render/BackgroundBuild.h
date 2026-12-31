// Port of BackgroundBuild.kt: a build handed to another thread, whose result the owner's thread takes or drops without waiting for it.
#pragma once

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

namespace Frontend
{

// what the building thread sees of a build
class BackgroundTask
{
public:
    virtual ~BackgroundTask() = default;
    // Builds, unless it was dropped; a result dropped meanwhile is deleted on this thread.
    virtual void Run() = 0;
    // From a thread that can't build, so the owner's does it at its next IsFinished.
    virtual void Refuse() = 0;
};

// the rest is for the owner's thread
template <typename T>
class BackgroundBuild : public BackgroundTask
{
public:
    explicit BackgroundBuild(std::function<std::unique_ptr<T>()> build) : Build(std::move(build)) {}

    void Run() override
    {
        if (Current() == State::Dropped)
            return;
        // Before the lock, so a dropped one is deleted without it
        std::unique_ptr<T> built = Build();
        const std::lock_guard lock(Lock);
        if (Now == State::Dropped)
            return;
        Result = std::move(built);
        Now = State::Finished;
        Changed.notify_all();
    }

    void Refuse() override
    {
        const std::lock_guard lock(Lock);
        if (Now == State::Waiting)
            Now = State::Refused;
        Changed.notify_all();
    }

    // whether Take has the result
    bool IsFinished()
    {
        if (Current() == State::Refused)
            Run();
        return Current() == State::Finished;
    }

    // until the other thread has run or refused it
    void Wait()
    {
        std::unique_lock lock(Lock);
        Changed.wait(lock, [this] { return Now != State::Waiting; });
    }

    // what was built, null if that failed; once, after IsFinished
    std::unique_ptr<T> Take() { return TakeResult(State::Finished); }

    // for a result nobody takes anymore
    void Drop() { TakeResult(State::Dropped); }

private:
    enum class State { Waiting, Refused, Finished, Dropped };

    State Current()
    {
        const std::lock_guard lock(Lock);
        return Now;
    }

    std::unique_ptr<T> TakeResult(State next)
    {
        const std::lock_guard lock(Lock);
        Now = next;
        return std::move(Result);
    }

    const std::function<std::unique_ptr<T>()> Build;
    std::mutex Lock;
    std::condition_variable Changed;
    // guarded by the lock
    State Now = State::Waiting;
    std::unique_ptr<T> Result;
};

}
