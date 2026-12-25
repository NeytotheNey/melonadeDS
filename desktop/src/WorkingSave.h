// The copy of a save that a game plays on, in the profile, and the way of its changes to the real save; each step leaves files a crash can't spoil.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "SaveDecision.h"

namespace Frontend
{

SaveContent ContentOf(const std::string& data);

// What a working copy's state.json says.
struct WorkingState
{
    // the game it's of, as its ROM's file
    std::string Rom;
    uint64_t RomPrint = 0;
    // the real save, and what the app last found or left there, with its file's time
    SaveId Target;
    SaveContent Base;
    int64_t BaseTime = 0;
    // the game's contents, the last one is the newest; the ones after Base may have got to the real save
    std::vector<SaveContent> Contents;
    // the size of the game's save memory: a shorter file was cut off
    uint64_t FullSize = 0;
    // the core's file in the folder
    std::string PlayName;
    bool operator==(const WorkingState&) const = default;
    bool IsBaseKnown() const { return Base.Size > 0 || Base.Hash == 0; }
};

// Bringing [Data] to the real save, in the real save's folder's own thread; it touches nothing in the profile.
struct DeliveryJob
{
    SaveId Target;
    // none when only the backups go there
    std::shared_ptr<const std::string> Data;
    // the contents that may be replaced there
    std::vector<SaveContent> Ours;
    // no game runs: what's there goes into the save backups first, and so do [Backups], or nothing is replaced
    bool IsAtStart = false;
    int Keep = 0;
    std::vector<std::filesystem::path> Backups;
};
struct Delivery
{
    enum class Result { Done, Away, Changed, Failed };
    Result What = Result::Failed;
    // the real save's file time with [Data] in it
    int64_t Time = 0;
    // the state loads' backups are beside the real save now
    bool HasBackups = false;
};
Delivery Deliver(const DeliveryJob& job);

// why a folder's save can't be used now
enum class KeptProblem
{
    None,
    // another run or another part of the app has it
    InUse,
    // a file in it can't be read or written
    NoAccess,
    // the file that says whose it is can't be used
    NoState,
    // what it kept isn't what the game saved
    Damaged,
};
// the same for the player, with the folder
std::string KeptProblemText(KeptProblem problem, const std::filesystem::path& folder);

// One folder in the profile's working-saves, locked while it's in use (its files are in README-details.md, "The working copy").
class WorkingSave
{
public:
    // a new one with [data] in it, which the real save has; null when it can't be made
    static std::shared_ptr<WorkingSave> Create(const std::filesystem::path& profileDir, const WorkingState& state, const std::string& data);
    struct Opened
    {
        // none with a Problem, or when the folder had no save and is gone
        std::shared_ptr<WorkingSave> Save;
        KeptProblem Problem = KeptProblem::None;
        // the game's last save in it was only begun
        bool WasCutOff = false;
    };
    // After its game ended or crashed: the newest save in [folder] is what waits, any other one is in its Backups.
    static Opened Open(const std::filesystem::path& folder, int keep);
    // the same, once more for up to [limit] while it's in use or a file can't be read
    static Opened OpenInTime(const std::filesystem::path& folder, std::chrono::milliseconds limit, int keep, const std::atomic<bool>* isCancelled = nullptr);
    struct Look
    {
        KeptProblem Problem = KeptProblem::None;
        WorkingState State;
        // something waits, with its time
        bool IsWaiting = false;
        int64_t Time = 0;
    };
    // what Open would find, without changing a file
    static Look LookAt(const std::filesystem::path& folder);
    // every folder in the profile's working-saves
    static std::vector<std::filesystem::path> FoldersIn(const std::filesystem::path& profileDir);
    // the state in [folder] without locking it, to see whose it is
    static std::optional<WorkingState> StateIn(const std::filesystem::path& folder);
    // a file in [folder] may be a save, whatever its state says
    static bool HasSaveIn(const std::filesystem::path& folder);
    // the start of the folders' names for the saves with [saveName]
    static std::string FolderNameOf(const std::string& saveName);
    ~WorkingSave();

    const std::filesystem::path& Folder() const { return Dir; }
    std::filesystem::path PlayFile() const { return Dir / PathOfPlay; }
    WorkingState State() const;
    // the game has loaded it, and its save memory is this large
    void SetFullSize(uint64_t size);

    // Takes what the core wrote since, if it's whole, onto the disk as waiting; any thread, not while the core writes.
    enum class Taken { Nothing, New, CutOff, Unread };
    Taken Take();
    // state.json and waiting.data have all that this object knows; else the next Take tries once more
    bool IsStored() const;
    // the core's file isn't a whole save: nothing was saved yet, it's being written, or the profile's disk is full
    bool IsCutOff() const;
    // what waits for the real save, with its time; nothing when all of it is there
    std::shared_ptr<const std::string> Waiting() const;
    int64_t WaitingTime() const;
    // what [save] has for its real save now
    DeliveryJob NextJob(int keep) const;
    // [job] was done: written down in the profile, and what isn't needed anymore goes
    void Settle(const DeliveryJob& job, const Delivery& delivery);
    // The app itself put another content into the real save (a restored backup): the player is asked before that's replaced.
    bool ForgetLeft();
    // what the game left last becomes one of the Backups, for a real save that can't be reached or was changed
    bool BackUpLeft(int keep);
    // the backups that state loads made and the ones of BackUpLeft and Open, which belong beside the real save
    std::vector<std::filesystem::path> Backups() const;
    bool HasAnything() const { return Waiting() != nullptr || !Backups().empty(); }
    // the folder goes, as nothing in it is needed
    void Remove();

private:
    class Lock;
    WorkingSave(std::filesystem::path folder, WorkingState state, std::unique_ptr<Lock> lock);
    // with Guard held: [data] is the newest one from now on
    void Keep(std::shared_ptr<const std::string> data, const SaveContent& content);
    // with Guard held; false when a file can't be written
    bool Store();

    const std::filesystem::path Dir, PathOfPlay;
    std::unique_ptr<Lock> Held;
    mutable std::mutex Guard;
    // under Guard: the state, and as state.json has it
    WorkingState Now, Stored;
    // what waits, and what waiting.data has
    std::shared_ptr<const std::string> Data, Written;
    // the core's file as it was taken last
    SaveContent Played;
    bool IsRemoved = false;
    // made, but the game hasn't loaded yet: it goes with the start
    bool IsUnused = false;
};

std::filesystem::path WorkingSavesFolder(const std::filesystem::path& profileDir);

}
