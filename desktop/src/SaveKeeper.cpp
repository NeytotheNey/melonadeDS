#include "SaveKeeper.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdio>
#include <thread>
#include <utility>

#include "SaveLocations.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

int64_t SteadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// to see that the core wrote its file, without reading it each time
std::pair<uint64_t, int64_t> StampOf(const fs::path& file)
{
#ifdef _WIN32
    // (libstdc++'s last_write_time only has whole seconds there)
    WIN32_FILE_ATTRIBUTE_DATA data {};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data))
        return {};
    return {((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow, ((int64_t)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime};
#else
    std::error_code error;
    auto time = fs::last_write_time(file, error);
    return {SaveFiles::SizeOf(file).value_or(0), error ? 0 : (int64_t)time.time_since_epoch().count()};
#endif
}

}

void FolderWatch::Update(FolderProbe& probe, int64_t nowMs)
{
    if (Folder.Path.empty())
        return;
    if (Asked && Asked->IsDone())
    {
        std::any answer = Asked->Result();
        const bool* isThere = std::any_cast<bool>(&answer);
        Away = !isThere || !*isThere;
        Asked.reset();
        SilentSince = 0;
    }
    Away = Away || (SilentSince && nowMs - SilentSince >= SaveKeeper::SILENCE_MS);
    if (Asked || (AskedAt && nowMs - AskedAt < SaveKeeper::WATCH_MS))
        return;
    AskedAt = nowMs;
    SilentSince = SilentSince ? SilentSince : nowMs;
    // (none while another thread is in there, or stuck)
    Asked = probe.Start({PathToUtf8(Folder.Path), [folder = Folder]() -> std::any { return IsThere(folder); }});
}

void SaveKeeper::Begin(std::shared_ptr<WorkingSave> save, bool isAway, int keep)
{
    *this = SaveKeeper();
    Save = std::move(save);
    Keep = keep;
    Now = isAway ? Trouble::Away : Trouble::None;
    Seen = Save ? StampOf(Save->PlayFile()) : Seen;
}

void SaveKeeper::Update(FolderProbe& probe, int64_t nowMs, bool isWriting)
{
    if (!Save)
        return;
    WritingSince = !isWriting ? 0 : WritingSince ? WritingSince : nowMs;
    if (Local && Local->IsDone())
        Local.reset();
    if (!Local && nowMs - LookedAt >= LOOK_MS)
        TakeStep(probe, nowMs, isWriting);
    DeliverStep(probe, nowMs);
}

void SaveKeeper::TakeStep(FolderProbe& probe, int64_t nowMs, bool isWriting)
{
    LookedAt = nowMs;
    auto stamp = StampOf(Save->PlayFile());
    if (isWriting || stamp == Seen)
        return;
    // (one the core began to write again meanwhile gets another stamp, so it's looked at once more)
    Seen = stamp;
    StartLocal(probe, [save = Save]() -> std::any { return save->Take(); });
}

void SaveKeeper::StartLocal(FolderProbe& probe, std::function<std::any()> work)
{
    Local = probe.Start({PathToUtf8(Save->Folder()), work});
    // without a thread it's done here
    if (!Local)
        (void)work();
}

void SaveKeeper::DeliverStep(FolderProbe& probe, int64_t nowMs)
{
    if (Local && Local->IsDone())
        Local.reset();
    if (Remote && Remote->IsDone())
    {
        std::any answer = Remote->Result();
        Remote.reset();
        SilentSince = 0;
        if (IsWatch)
        {
            const bool* isThere = std::any_cast<bool>(&answer);
            if (!isThere || !*isThere)
                Now = Trouble::Away;
            else if (Now == Trouble::Away)
                Now = Trouble::None;
        }
        else
        {
            const Delivery* delivery = std::any_cast<Delivery>(&answer);
            OnDelivered(probe, delivery ? *delivery : Delivery());
        }
    }
    if (SilentSince && nowMs - SilentSince >= SILENCE_MS)
        Now = Trouble::Away;
    if (Remote || Local || (CheckedAt && nowMs - CheckedAt < STEP_MS))
        return;
    CheckedAt = nowMs;
    const bool hasNews = Save->HasAnything() && (Now != Trouble::Changed || IsForced);
    const bool isQuick = hasNews && (Now == Trouble::None || IsForced);
    if (!isQuick && AskedAt && nowMs - AskedAt < WATCH_MS)
        return;
    AskedAt = nowMs;
    IsWatch = !hasNews;
    const SaveId target = Save->State().Target;
    const fs::path folder = PathFromUtf8(target.File).parent_path();
    if (IsWatch)
        Remote = probe.Start({PathToUtf8(folder), [folder, place = target.Place]() -> std::any { return IsThere({folder, place}); }});
    else
    {
        Sending = DeliveryOf(*Save, Keep);
        Sending.IsForced = Sending.BacksUp = IsForced;
        Remote = probe.Start({PathToUtf8(folder), [job = Sending]() -> std::any { return Deliver(job); }});
    }
    // also while an older thread is still stuck in there
    if (!SilentSince)
        SilentSince = nowMs;
}

void SaveKeeper::OnDelivered(FolderProbe& probe, const Delivery& delivery)
{
    using Result = Delivery::Result;
    // how often in a row a write may fail before the player hears of it
    constexpr int FAILURES_TOLD = 3;
    if (delivery.What == Result::Done)
    {
        Failures = 0;
        IsForced = false;
        Now = Trouble::None;
        // (after a crash before this, the next start sees that the real save has it)
        StartLocal(probe, [save = Save, job = Sending, delivery]() -> std::any { return Settle(*save, job, delivery); });
        return;
    }
    if (delivery.What == Result::InPlace)
        StartLocal(probe, [save = Save, old = delivery.There]() -> std::any { return save->KeepReplaced(old); });
    if (delivery.What == Result::InPlace || delivery.What == Result::Failed)
        Now = ++Failures >= FAILURES_TOLD ? Trouble::Failing : Now;
    else
        Now = delivery.What == Result::Changed ? Trouble::Changed : Trouble::Away;
}

SaveKeeper::Ending SaveKeeper::End(FolderProbe& probe, std::chrono::milliseconds limit)
{
    Ending ending;
    if (!Save)
        return ending;
    const int64_t until = SteadyMs() + limit.count();
    auto finishLocal = [&]
    {
        // (the profile's disk answers)
        while (Local && !Local->IsDone())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        Local.reset();
    };
    finishLocal();
    // the core has written its last by now
    ending.IsCutOff = Save->Take() == WorkingSave::Taken::CutOff || (WritingSince && Save->IsCutOff());
    if (ending.IsCutOff)
        fprintf(stderr, "saves: the core's last save is cut off\n");
    AskedAt = CheckedAt = 0;
    while (Save->HasAnything() && (Now == Trouble::None || Now == Trouble::Failing) && SteadyMs() < until)
    {
        DeliverStep(probe, SteadyMs());
        finishLocal();
        CheckedAt = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    ending.IsWaiting = Save->Waiting() != nullptr;
    ending.Left = Save->State().Base;
    if (!Save->HasAnything() && !ending.IsCutOff)
        Save->Remove();
    Save.reset();
    return ending;
}

}
