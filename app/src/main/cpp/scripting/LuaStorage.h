#ifndef LUASTORAGE_H
#define LUASTORAGE_H

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// From lua.h, which is only included by the .cpp files
struct lua_State;

namespace MelonDSAndroid::LuaStorage
{

/** Most a script can store, encoded: the whole blob size including the header. */
constexpr size_t kMaxSize = 256 * 1024;
constexpr size_t kMaxKeyLength = 256;
/** How deep tables can go: a table in a stored value is level 1, one inside it level 2. */
constexpr int kMaxDepth = 16;

/** The blob layout is in docs/code-notes.md. */
constexpr size_t kBlobHeaderSize = 9;
constexpr size_t kBlobEntryOverhead = 8;

/** A script's melon.storage, key to encoded value, kept outside the Lua state and sorted so the same data gives the same blob. */
struct Store
{
    std::map<std::string, std::string, std::less<>> entries;
    // The size [encodeBlob] would give, kept up to date as entries change
    size_t size = kBlobHeaderSize;
    // Changed since the last snapshot
    bool isDirty = false;
    // flush() was called in this frame
    bool isFlushRequested = false;
    // A value being encoded, a member rather than a local so that a Lua error (a longjmp) can't leak it
    std::string scratch;

    void clear();
};

enum class EncodeError
{
    None,
    // A value of a type that can't be stored (functions, userdata, threads), which [encodeValue] gives in badType
    ValueType,
    // A table key that isn't a string or an integer
    KeyType,
    TooDeep,
    // A table that contains itself
    Cycle,
    // Over the size limit given to [encodeValue]
    TooLarge,
};

/** Encodes the value at [index] into [out] (tables copied deeply) without raising a Lua error; [badType] names a bad type. */
EncodeError encodeValue(lua_State* L, int index, std::string& out, size_t limit, int& badType);

/** The message a script sees for [error], with a %s for the type name in ValueType's. */
const char* getErrorMessage(EncodeError error);

/** Pushes a copy of an encoded value that [encodeValue] made or [decodeBlob] checked. */
void pushValue(lua_State* L, std::string_view encoded);

/** Whether [encoded] is exactly one well-formed value within the depth limit. */
bool isValidValue(std::string_view encoded);

/** The whole store as a blob, or empty when it has no entries (so the saved file can go). */
std::string encodeBlob(const Store& store);

/** Replaces [store]'s entries with the blob's, or returns false and leaves it empty if the blob is corrupt. */
bool decodeBlob(std::string_view blob, Store& store);

/** A snapshot of one script's store waiting for the app to save; [data] is empty when the store is. */
struct Snapshot
{
    std::string gameKey;
    std::string scriptName;
    std::string data;
};

/** Adds a snapshot to the global outbox, replacing an older one for the script; true if the outbox was empty (wake the app). */
bool pushSnapshot(Snapshot snapshot);

/** Takes everything out of the outbox, oldest first. */
std::vector<Snapshot> drainSnapshots();

/** Puts drained snapshots back in front of the outbox, except where a script pushed a newer one meanwhile. */
void restoreSnapshots(std::vector<Snapshot> snapshots);

}

#endif //LUASTORAGE_H
