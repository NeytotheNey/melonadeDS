// The copy of a save that a game plays on, in the profile, and the way of its changes to the real save; each step leaves files a crash can't spoil.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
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
    uint64_t RomSize = 0;
    int64_t RomTime = 0;
    // the real save, and what the app last found or left there
    SaveId Target;
    SaveContent Base;
    // what the app may have put there since: written down before the real save is touched
    std::vector<SaveContent> Sent;
    // the real save is being written over in place, so it can be part old and part new
    bool IsInPlace = false;
    // the size of the game's save memory: a shorter file was cut off
    uint64_t FullSize = 0;
};

// One folder in the profile's working-saves, locked while it's in use (its files are in README-details.md, "The working copy").
class WorkingSave
{
public:
    // a new one with [data] in it; null when it can't be made
    static std::shared_ptr<WorkingSave> Create(const std::filesystem::path& profileDir, const WorkingState& state, const std::string& data);
    // Null when another run has it, or when it has nothing of use, and then it's removed; [wasCutOff]: the game's last save in it was only begun.
    static std::shared_ptr<WorkingSave> Open(const std::filesystem::path& folder, bool* wasCutOff = nullptr);
    // every folder in the profile's working-saves
    static std::vector<std::filesystem::path> FoldersIn(const std::filesystem::path& profileDir);
    // the state in [folder] without locking it, for a list
    static std::optional<WorkingState> StateIn(const std::filesystem::path& folder);
    ~WorkingSave();

    const std::filesystem::path& Folder() const { return Dir; }
    std::filesystem::path PlayFile() const;
    WorkingState State() const;
    // the game has loaded it, and its save memory is this large
    void SetFullSize(uint64_t size);

    // Takes what the core wrote since, if it's whole, onto the disk as waiting; any thread, not while the core writes.
    enum class Taken { Nothing, New, CutOff };
    Taken Take();
    // the core's file isn't a whole save: nothing was saved yet, it's being written, or the profile's disk is full
    bool IsCutOff() const;
    // what waits for the real save, with its time; nothing when all of it is there
    std::shared_ptr<const std::string> Waiting() const;
    int64_t WaitingTime() const;
    // before the real save, which has [old], is written over in place
    bool KeepReplaced(const std::string& old);
    std::string Replaced() const;
    // the real save has [content] now
    bool MarkDelivered(const SaveContent& content);
    // the backups that state loads made, which belong beside the real save
    std::vector<std::filesystem::path> Backups() const;
    void ForgetBackups(const std::vector<std::filesystem::path>& files);
    bool HasAnything() const { return Waiting() != nullptr || !Backups().empty(); }
    // the folder goes, as nothing in it is needed
    void Remove();

private:
    class Lock;
    WorkingSave(std::filesystem::path folder, WorkingState state, std::unique_ptr<Lock> lock);
    // with Guard held
    bool StoreState();
    bool IsWhole(uint64_t size) const;

    std::filesystem::path Dir;
    std::unique_ptr<Lock> Held;
    mutable std::mutex Guard;
    // under Guard
    WorkingState Now;
    std::shared_ptr<const std::string> Data;
    // the core's file as it was taken last
    SaveContent Played;
    bool IsRemoved = false;
    // made, but the game hasn't loaded yet: it goes with the start
    bool IsUnused = false;
};

std::filesystem::path WorkingSavesFolder(const std::filesystem::path& profileDir);

// Bringing [Data] to the real save, in the real save's folder's own thread; it touches nothing in the profile.
struct DeliveryJob
{
    SaveId Target;
    std::shared_ptr<const std::string> Data;
    // the contents that are the app's own there
    SaveContent Base;
    std::vector<SaveContent> Sent;
    // the old content, when the real save is known to be part old and part new
    bool IsInPlace = false;
    std::string Replaced;
    // over a save that something else changed, as the player said
    bool IsForced = false;
    // the content there goes into the save backups first; without that a changed one isn't touched
    bool BacksUp = false;
    int Keep = 0;
    // writing over the file in place is allowed, as its content is kept in the profile
    bool MayWriteInPlace = false;
    std::vector<std::filesystem::path> Backups;
};
struct Delivery
{
    // InPlace: it can't be replaced in one step, so its content, in [There], has to be kept first
    enum class Result { Done, Away, Changed, Failed, InPlace };
    Result What = Result::Failed;
    std::string There;
    int64_t Time = 0;
    // the state loads' backups are beside the real save now
    bool HasBackups = false;
};
Delivery Deliver(const DeliveryJob& job);
// what [save] has for its real save now
DeliveryJob DeliveryOf(const WorkingSave& save, int keep);
// writes down in the profile that [job] is done
bool Settle(WorkingSave& save, const DeliveryJob& job, const Delivery& delivery);
// All steps for a save that waited, with [deliver] for Deliver in the folder's own thread; the real save's old content is backed up first.
Delivery::Result BringBack(WorkingSave& save, bool isForced, int keep, const std::function<Delivery(const DeliveryJob& job)>& deliver = Deliver);

}
