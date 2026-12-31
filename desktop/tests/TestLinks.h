// Links for the tests, since libstdc++ can't make them on Windows, and network paths
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>

#include "FileUtil.h"
#include "Settings.h"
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

#ifdef _WIN32
// a junction, which Windows lets everyone make
inline bool MakeJunction(const std::filesystem::path& folder, const std::filesystem::path& link)
{
    return _wsystem((L"mklink /J \"" + link.wstring() + L"\" \"" + folder.wstring() + L"\" > nul").c_str()) == 0;
}

// [folder] of drive C: through this PC's own share of it; empty, and said, where that can't be reached
inline std::filesystem::path ByNetwork(const std::filesystem::path& folder)
{
    std::wstring drive = folder.root_name().wstring();
    std::filesystem::path shared = L"\\\\localhost\\" + drive.substr(0, 1) + L"$\\" + folder.relative_path().wstring();
    if (Frontend::IsFolder(shared))
        return shared;
    printf("skipped a test: %s can't be reached\n", Frontend::PathToUtf8(shared).c_str());
    return {};
}
#endif

}
