// Links for the tests, since libstdc++ neither makes nor sees them on Windows
#pragma once

#include <cstdio>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Tests
{

// False, and said, where links can't be made (Windows without its developer mode); the test then ends there.
inline bool MakeLink(const std::filesystem::path& target, const std::filesystem::path& link, bool isFolder = false)
{
#ifdef _WIN32
    DWORD flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE | (isFolder ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0);
    std::filesystem::path wanted = target;
    if (CreateSymbolicLinkW(link.c_str(), wanted.make_preferred().c_str(), flags))
        return true;
    printf("skipped a test: Windows doesn't let it make a link (error %lu)\n", GetLastError());
    return false;
#else
    (void)isFolder;
    std::filesystem::create_symlink(target, link);
    return true;
#endif
}

inline bool IsLink(const std::filesystem::path& path)
{
#ifdef _WIN32
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return std::filesystem::is_symlink(path);
#endif
}

// remove_all, which goes through folder links on Windows and deletes what they lead to
inline void RemoveTree(const std::filesystem::path& folder)
{
    std::error_code error;
#ifdef _WIN32
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        if (!IsLink(it->path()))
        {
            if (it->is_directory())
                RemoveTree(it->path());
        }
        else if (!RemoveDirectoryW(it->path().c_str()))
            DeleteFileW(it->path().c_str());
    }
#endif
    std::filesystem::remove_all(folder, error);
}

}
