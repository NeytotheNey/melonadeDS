// A file write that never leaves a cut file in place of the old one, and paths and links where libstdc++ gets Windows' wrong.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <system_error>

namespace Frontend
{

// [size] bytes of [data] to [file] through [file] + [tempSuffix] next to it, which replaces [file] in one step only once it is written
// and closed without an error; false (the old file kept, the temp file gone) on any failure. Makes [file]'s folder when it isn't there.
// [isDurable]: it's on the disk before it replaces [file], so a power cut can't leave an empty one; that can take a while.
// On Windows it also waits up to 200 ms for another program that has [file] open.
// [refusal]: set when the temp file can't be opened or can't take [file]'s place, with the system's error; not for a failed write or disk.
bool WriteFileAtomically(const std::filesystem::path& file, const void* data, size_t size, const char* tempSuffix = ".tmp",
    bool isDurable = false, std::error_code* refusal = nullptr);
// What was written to [path] so far put on the disk itself; for a folder its list of files (nothing to do on Windows).
enum class FlushResult { Done, NotOpened, Failed };
FlushResult FlushToDisk(const std::filesystem::path& path);

// Whether [path] starts with \\server on Windows, where libstdc++ sees a path on the current drive; never on Linux.
bool IsNetworkPath(const std::filesystem::path& path);
// fs::absolute, which leaves a network path as it is
std::filesystem::path AbsolutePath(const std::filesystem::path& path, std::error_code& error);
// lexically_normal, which keeps a network path's server
std::filesystem::path NormalPath(const std::filesystem::path& path);
// weakly_canonical, which follows links on Windows too
std::filesystem::path ResolvedPath(const std::filesystem::path& path, std::error_code& error);

// Whether [path] is a link itself, or a junction.
bool IsLink(const std::filesystem::path& path);
// fs::remove_all, which on Windows goes through folder links and deletes what is behind them
uintmax_t RemoveTree(const std::filesystem::path& path, std::error_code& error);
// create_directories, which finds no way past a network share's root
void MakeFolders(const std::filesystem::path& folder, std::error_code& error);
// Whether nothing is at [path], not even a link that leads nowhere; false when that can't be told.
bool IsMissing(const std::filesystem::path& path);
// fs::is_directory, which sees a network share's root too
bool IsFolder(const std::filesystem::path& path);
// Whether [path] is on a disk of this computer; false when that can't be told.
bool IsOnLocalDisk(const std::filesystem::path& path);
// Whether a process of this computer has [id]; true when that can't be told.
bool IsProcessRunning(int id);
// The size of [file], or of the file a link there leads to.
uint64_t FileSize(const std::filesystem::path& file, std::error_code& error);
// The file to replace for a write to [file], so a link there stays one; an error when it leads nowhere or something else than a file is there.
std::filesystem::path WriteTarget(const std::filesystem::path& file, std::error_code& error);
// Whether [file] is a link that leads to no file.
bool IsDeadLink(const std::filesystem::path& file);
// Makes [file], empty, when nothing is there; false when it can't, and for a dead link, whose own file may be on a drive that is away.
bool EnsureFile(const std::filesystem::path& file);
// Whether [file], which is there, may be written; on Windows a program that lets nobody else write it is waited for, up to 200 ms.
bool CanWrite(const std::filesystem::path& file);
// Whether a file can be made in [folder], tried with one that is removed again.
bool CanWriteIn(const std::filesystem::path& folder);

}
