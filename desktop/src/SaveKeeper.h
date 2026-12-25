// Brings what the running game saves from its working copy to the real save, off the UI thread, and watches the real save's folder; UI thread.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "FolderProbe.h"
#include "SaveLocations.h"
#include "WorkingSave.h"

namespace Frontend
{

// Asks about once a second whether a folder is there; gone, or silent for a minute, it's away.
class FolderWatch
{
public:
    void Begin(const SaveFolder& folder) { *this = FolderWatch(); Folder = folder; }
    void Update(FolderProbe& probe, int64_t nowMs);
    bool IsAway() const { return Away; }
    // it's away, or at least slower to answer than anybody would wait for
    bool IsSilent(int64_t nowMs) const { return Away || (SilentSince && nowMs - SilentSince > SLOW_MS); }

    static constexpr int64_t SLOW_MS = 1000;

private:
    SaveFolder Folder;
    std::optional<FolderProbe::Ticket> Asked;
    int64_t AskedAt = 0, SilentSince = 0;
    bool Away = false;
};

class SaveKeeper
{
public:
    // Away: the folder is gone or doesn't answer; Failing: the save can't be written there; Changed: something else changed it
    enum class Trouble { None, Away, Failing, Changed };

    void Begin(std::shared_ptr<WorkingSave> save, int keep);
    // Each pass of the main loop; [isWriting]: the core is writing its file, or is about to.
    void Update(FolderProbe& probe, int64_t nowMs, bool isWriting);
    struct Ending
    {
        bool IsWaiting = false;
        // the core couldn't write the last save whole; the folder stays, so the next start can tell it as well
        bool IsCutOff = false;
        // what the real save has as far as the app knows, for the game's record
        WorkingState Left;
    };
    // The game is over: what's left is brought back within [limit], or waits in the profile; [backsUp]: what it left goes into the save backups too.
    Ending End(FolderProbe& probe, std::chrono::milliseconds limit, bool backsUp);
    // After End: the working copy goes, unless something is in it or the record of its save isn't stored.
    void Close(bool isRecorded);

    bool IsActive() const { return Save != nullptr; }
    // the running game's folder in the profile
    std::filesystem::path Folder() const { return Save ? Save->Folder() : std::filesystem::path(); }
    Trouble State() const { return Now; }
    bool IsSilent(int64_t nowMs) const { return Now == Trouble::Away || (SilentSince && nowMs - SilentSince > FolderWatch::SLOW_MS); }
    // the core has tried to write its file for a while
    bool IsProfileFull(int64_t nowMs) const { return WritingSince && nowMs - WritingSince > STUCK_MS && Save->IsCutOff(); }
    void SetKeep(int keep) { Keep = keep; }

    static constexpr int64_t STEP_MS = 100, LOOK_MS = 500, WATCH_MS = 1000, SILENCE_MS = 60 * 1000, STUCK_MS = 15 * 1000, BACKUPS_MS = 60 * 1000;

private:
    void TakeStep(FolderProbe& probe, int64_t nowMs, bool isWriting);
    void DeliverStep(FolderProbe& probe, int64_t nowMs);
    void OnDelivered(FolderProbe& probe, const Delivery& delivery);
    void StartLocal(FolderProbe& probe, std::function<std::any()> work);
    // the local job's result once it's there
    void FinishLocal();
    void OnLocal(const std::any& result);
    // something can be brought to the real save's folder now
    bool HasNews(int64_t nowMs) const;
    // adds what the game left to the real save's backups, for [limit] at most; false when it isn't there
    bool BackUpLeft(FolderProbe& probe, int64_t until);

    std::shared_ptr<WorkingSave> Save;
    Trouble Now = Trouble::None;
    int Keep = 0;
    // the last save was only begun when the game ended
    bool IsCutOff = false;
    // work in the profile: one job at a time, as the files belong together
    std::optional<FolderProbe::Ticket> Local;
    int64_t LookedAt = 0;
    // the core's file as it was taken last: its size and time
    std::pair<uint64_t, int64_t> Seen;
    // work in the real save's folder, and since when it hasn't answered
    std::optional<FolderProbe::Ticket> Remote;
    DeliveryJob Sending;
    // the last save that got there
    std::shared_ptr<const std::string> Delivered;
    // when the state loads' backups couldn't be put there, so that isn't tried all the time
    int64_t BackupsFailedAt = 0;
    bool IsWatch = false;
    int64_t AskedAt = 0, CheckedAt = 0, SilentSince = 0;
    int64_t WritingSince = 0;
    int Failures = 0;
};

}
