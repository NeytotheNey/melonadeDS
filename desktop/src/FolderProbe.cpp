#include "FolderProbe.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <utility>

namespace Frontend
{

struct FolderProbe::Shared
{
    std::mutex Lock;
    std::condition_variable Done;
    // the folders a thread is in (under Lock)
    std::set<std::string> Busy;
};

struct FolderProbe::Ticket::Shared
{
    mutable std::mutex Lock;
    // under Lock
    bool IsDone = false;
    std::any Result;
};

bool FolderProbe::Ticket::IsDone() const
{
    std::lock_guard guard(Data->Lock);
    return Data->IsDone;
}

std::any FolderProbe::Ticket::Result() const
{
    std::lock_guard guard(Data->Lock);
    return Data->Result;
}

std::shared_ptr<FolderProbe::Shared> FolderProbe::MakeShared()
{
    return std::make_shared<Shared>();
}

bool FolderProbe::StartLocked(const std::shared_ptr<Shared>& state, const Job& job, const std::shared_ptr<Ticket::Shared>& ticket)
{
    if (!state->Busy.insert(job.Folder).second)
        return false;
    try
    {
        std::thread([state, job, ticket]
        {
            std::any result;
            try
            {
                result = job.Work();
            }
            catch (const std::exception& e)
            {
                fprintf(stderr, "saves: looking in %s failed: %s\n", job.Folder.c_str(), e.what());
            }
            {
                std::lock_guard guard(ticket->Lock);
                ticket->Result = std::move(result);
                ticket->IsDone = true;
            }
            std::lock_guard guard(state->Lock);
            state->Busy.erase(job.Folder);
            state->Done.notify_all();
        }).detach();
    }
    catch (const std::system_error& e)
    {
        fprintf(stderr, "saves: no thread to look in %s: %s\n", job.Folder.c_str(), e.what());
        state->Busy.erase(job.Folder);
        std::lock_guard guard(ticket->Lock);
        ticket->IsDone = true;
    }
    return true;
}

std::vector<std::any> FolderProbe::Run(const std::vector<Job>& jobs, const Patience& patience)
{
    // how often a cancel is looked for
    constexpr std::chrono::milliseconds STEP(50);
    const auto begin = std::chrono::steady_clock::now();
    std::vector<std::shared_ptr<Ticket::Shared>> tickets(jobs.size());
    std::vector<bool> started(jobs.size());
    for (std::shared_ptr<Ticket::Shared>& ticket : tickets)
        ticket = std::make_shared<Ticket::Shared>();
    auto isFinished = [&]
    {
        bool isAllDone = true;
        for (size_t i = 0; i < jobs.size(); i++)
        {
            started[i] = started[i] || StartLocked(State, jobs[i], tickets[i]);
            std::lock_guard guard(tickets[i]->Lock);
            isAllDone = isAllDone && tickets[i]->IsDone;
        }
        return isAllDone;
    };
    // what isn't there by then counts as no answer
    auto waitUntil = [&](std::chrono::steady_clock::time_point until)
    {
        std::unique_lock lock(State->Lock);
        bool isDone = isFinished();
        while (!isDone && std::chrono::steady_clock::now() < until && !(patience.IsCancelled && *patience.IsCancelled))
            isDone = State->Done.wait_until(lock, std::min(until, std::chrono::steady_clock::now() + STEP), isFinished);
        return isDone;
    };
    auto results = [&]
    {
        std::vector<std::any> answers;
        for (const std::shared_ptr<Ticket::Shared>& ticket : tickets)
        {
            std::lock_guard guard(ticket->Lock);
            answers.push_back(ticket->IsDone ? ticket->Result : std::any());
        }
        return answers;
    };
    if (!waitUntil(begin + patience.Short) && patience.NeedsMore && patience.NeedsMore(results()))
    {
        if (patience.OnSlow)
            patience.OnSlow();
        (void)waitUntil(begin + patience.Long);
    }
    return results();
}

std::optional<FolderProbe::Ticket> FolderProbe::Start(Job job)
{
    Ticket ticket;
    ticket.Data = std::make_shared<Ticket::Shared>();
    std::lock_guard guard(State->Lock);
    return StartLocked(State, job, ticket.Data) ? std::optional(ticket) : std::nullopt;
}

size_t FolderProbe::RunningThreads() const
{
    std::lock_guard guard(State->Lock);
    return State->Busy.size();
}

}
