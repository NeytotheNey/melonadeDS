// A tree of roms/, saves/ and profile/ in a temporary folder of its own, for the tests about saves
#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <unistd.h>

namespace Tests
{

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
        std::filesystem::remove_all(Root, error);
    }

    static void Write(const std::filesystem::path& file, const std::string& text)
    {
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream(file, std::ios::binary) << text;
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
            files[it->path().native()] = isFile ? "=" + std::string(std::istreambuf_iterator<char>(in), {}) : it->is_symlink(kind) ? "link" : "other";
        }
        return files;
    }

    // one of its own for each test and each run
    static std::filesystem::path NewRoot()
    {
        static int count = 0;
        return std::filesystem::temp_directory_path() / ("melonade-tests-saves-" + std::to_string(getpid()) + "-" + std::to_string(count++));
    }

    const std::filesystem::path Root = NewRoot();
    const std::filesystem::path Roms = Root / "roms", Saves = Root / "saves", Profile = Root / "profile";
    const std::filesystem::path Rom = Roms / "Game.nds", Beside = Roms / "Game.sav", InFolder = Saves / "Game.sav";
    std::vector<std::filesystem::path> Locked;
};

}
