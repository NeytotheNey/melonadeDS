// A tree of roms/, saves/ and profile/ in a temporary folder of its own, for the tests about saves
#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "FileUtil.h"
#include "Settings.h"
#include "TestLinks.h"

namespace Tests
{

#ifdef _WIN32
// another program that has [file] open, and lets others do what's in [share] meanwhile
struct HeldFile
{
    HeldFile(const std::filesystem::path& file, DWORD share)
        : Handle(CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~HeldFile() { CloseHandle(Handle); }
    const HANDLE Handle;
};
#endif

struct SaveTree
{
    SaveTree()
    {
        for (const std::filesystem::path& folder : {Roms, Saves, Profile})
            std::filesystem::create_directories(folder);
        Write(Rom, "rom");
    }

    ~SaveTree()
    {
        std::error_code error;
        for (const std::filesystem::path& locked : Locked)
            std::filesystem::permissions(locked, std::filesystem::perms::owner_all, error);
        Frontend::RemoveTree(Root, error);
    }

    static void Write(const std::filesystem::path& file, const std::string& text)
    {
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream(file, std::ios::binary) << text;
    }

    // a drive that goes or comes back; Windows moves no folder while something looks into it
    static void Move(const std::filesystem::path& from, const std::filesystem::path& to)
    {
        std::error_code error;
        for (int i = 0; i < 500; i++)
        {
            std::filesystem::rename(from, to, error);
            if (!error)
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::filesystem::rename(from, to);
    }

    void Lock(const std::filesystem::path& path, std::filesystem::perms perms)
    {
        Locked.push_back(path);
        std::filesystem::permissions(path, perms);
    }

    // every path with its file's bytes, or what else it is
    std::map<std::string, std::string> Files() const
    {
        namespace fs = std::filesystem;
        std::map<std::string, std::string> files;
        std::error_code error;
        for (fs::recursive_directory_iterator it(Root, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
        {
            std::error_code kind;
            std::ifstream in(it->path(), std::ios::binary);
            bool isFile = it->is_regular_file(kind);
            files[Frontend::PathToUtf8(it->path())] = isFile ? "=" + std::string(std::istreambuf_iterator<char>(in), {}) : it->is_symlink(kind) ? "link" : "other";
        }
        return files;
    }

    // one of its own for each test and each run
    static std::filesystem::path NewRoot()
    {
        static int count = 0;
#ifdef _WIN32
        const int run = _getpid();
#else
        const int run = getpid();
#endif
        return std::filesystem::temp_directory_path() / ("melonade-tests-saves-" + std::to_string(run) + "-" + std::to_string(count++));
    }

    const std::filesystem::path Root = NewRoot();
    const std::filesystem::path Roms = Root / "roms", Saves = Root / "saves", Profile = Root / "profile";
    const std::filesystem::path Rom = Roms / "Game.nds", Beside = Roms / "Game.sav", InFolder = Saves / "Game.sav";
    std::vector<std::filesystem::path> Locked;
};

}
