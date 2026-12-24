// A file write that never leaves a cut file in place of the old one.
#pragma once

#include <cstddef>
#include <filesystem>

namespace Frontend
{

// [size] bytes of [data] to [file] through [file] + [tempSuffix] next to it, which replaces [file] in one step only once it is written
// and closed without an error; false (the old file kept, the temp file gone) on any failure. Makes [file]'s folder when it isn't there.
// [isDurable]: it's on the disk before it replaces [file], so a power cut can't leave an empty one; that can take a while.
bool WriteFileAtomically(const std::filesystem::path& file, const void* data, size_t size, const char* tempSuffix = ".tmp",
    bool isDurable = false);
// What was written to [path] so far put on the disk itself; for a folder its list of files (nothing to do on Windows).
enum class FlushResult { Done, NotOpened, Failed };
FlushResult FlushToDisk(const std::filesystem::path& path);

}
