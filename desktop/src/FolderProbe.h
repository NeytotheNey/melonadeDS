// File work in folders that may never answer (a network drive whose server is gone): each folder on a thread of its own, which nothing waits for.
#pragma once

#include <any>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

class FolderProbe
{
public:
    // [Work] must hold all it uses by value, as it can go on after everything else is gone
    struct Job { std::string Folder; std::function<std::any()> Work; };

    // One job's result once it's there; empty when the work threw or its thread couldn't start.
    class Ticket
    {
    public:
        bool IsDone() const;
        std::any Result() const;

    private:
        friend class FolderProbe;
        struct Shared;
        std::shared_ptr<Shared> Data;
    };

    // How long to wait: [Short], and on until [Long] while [NeedsMore] says so of the results so far, with [OnSlow] called once then.
    struct Patience
    {
        std::chrono::milliseconds Short {2000}, Long {20000};
        std::function<bool(const std::vector<std::any>& results)> NeedsMore;
        std::function<void()> OnSlow;
        // set from another thread, it ends the wait
        std::shared_ptr<std::atomic<bool>> IsCancelled;
    };
    // The results in the jobs' order, empty for a folder that didn't answer in time; any thread. One folder's jobs run one after another.
    std::vector<std::any> Run(const std::vector<Job>& jobs, const Patience& patience);
    std::vector<std::any> Run(const std::vector<Job>& jobs, std::chrono::milliseconds limit) { return Run(jobs, Patience {limit, limit, {}, {}, {}}); }
    // Starts one job without waiting; nothing while an earlier one is still in that folder.
    std::optional<Ticket> Start(Job job);
    // the threads still in a folder
    size_t RunningThreads() const;

private:
    struct Shared;
    // with [state] locked: starts it, unless its folder has one
    static bool StartLocked(const std::shared_ptr<Shared>& state, const Job& job, const std::shared_ptr<Ticket::Shared>& ticket);

    // shared with the threads, so they never touch this object
    std::shared_ptr<Shared> State = MakeShared();
    static std::shared_ptr<Shared> MakeShared();
};

}
