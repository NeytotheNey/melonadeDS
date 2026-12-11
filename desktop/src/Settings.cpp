#include "Settings.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <chrono>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace Frontend
{

// Uses Windows conversions, which never throw and give U+FFFD for invalid text.
std::string ParseJson(const std::string& text, picojson::value& out)
{
    // the deepest the arrays and objects nest, outside strings
    constexpr int MAX_NESTING = 64;
    int depth = 0, deepest = 0;
    bool inString = false;
    for (size_t i = 0; i < text.size(); i++)
    {
        char c = text[i];
        if (inString)
        {
            if (c == '\\')
                i++;
            else if (c == '"')
                inString = false;
        }
        else if (c == '"')
            inString = true;
        else if (c == '[' || c == '{')
            deepest = std::max(deepest, ++depth);
        else if (c == ']' || c == '}')
            depth--;
        if (deepest > MAX_NESTING)
            return "nested deeper than " + std::to_string(MAX_NESTING);
    }
    try
    {
        return picojson::parse(out, text);
    }
    catch (const std::exception& e)
    {
        std::string error = e.what();
        return error.empty() ? "a value picojson can't hold" : error;
    }
}

#ifndef _WIN32
// Linux paths are bytes, UTF-8 by convention, so neither direction converts
fs::path PathFromUtf8(const std::string& text)
{
    return fs::path(text);
}

std::string PathToUtf8(const fs::path& path)
{
    return path.native();
}

fs::path InstalledDataDir()
{
    std::error_code ec;
    fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (ec)
        return {};
    fs::path dir = exe.parent_path().parent_path() / "share" / "melonadeDS";
    return fs::is_directory(dir, ec) ? dir : fs::path();
}

fs::path FindDataFile(const std::string& installed, const std::string& inSource)
{
    std::error_code ec;
    fs::path dir = InstalledDataDir();
    if (!dir.empty() && fs::exists(dir / installed, ec))
        return dir / installed;
    return fs::path(MELONADE_THIRD_PARTY_DIR) / inSource;
}

namespace
{

// $[variable] when it's an absolute path (the XDG spec ignores a relative one), else $HOME/[fallback]; empty without either
fs::path XdgBase(const char* variable, const char* fallback)
{
    const char* value = getenv(variable);
    if (value && *value && fs::path(value).is_absolute())
        return fs::path(value);
    const char* home = getenv("HOME");
    if (home && *home)
        return fs::path(home) / fallback;
    return {};
}

}

fs::path XdgConfigHome()
{
    return XdgBase("XDG_CONFIG_HOME", ".config");
}

fs::path XdgCacheDir()
{
    fs::path base = XdgBase("XDG_CACHE_HOME", ".cache");
    return base.empty() ? base : base / "melonadeDS";
}

fs::path XdgPicturesDir()
{
    const char* home = getenv("HOME");
    if (!home || !*home)
        return {};
    // user-dirs.dirs (xdg-user-dirs) has lines like XDG_PICTURES_DIR="$HOME/Pictures", or an absolute path in the quotes
    fs::path pictures = fs::path(home) / "Pictures";
    fs::path config = XdgConfigHome();
    std::ifstream in(config / "user-dirs.dirs");
    std::string line;
    const std::string key = "XDG_PICTURES_DIR=\"";
    while (!config.empty() && std::getline(in, line))
    {
        if (line.compare(0, key.size(), key) != 0 || line.size() < key.size() + 1 || line.back() != '"')
            continue;
        std::string value = line.substr(key.size(), line.size() - key.size() - 1);
        if (value.compare(0, 6, "$HOME/") == 0)
            pictures = fs::path(home) / value.substr(6);
        else if (!value.empty() && value[0] == '/')
            pictures = fs::path(value);
    }
    return pictures / "melonadeDS";
}
#else
fs::path PathFromUtf8(const std::string& text)
{
    if (text.empty())
        return fs::path();
    int len = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring wide(len > 0 ? len : 0, L'\0');
    if (len > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), len);
    return fs::path(std::move(wide));
}

std::string PathToUtf8(const fs::path& path)
{
    const std::wstring& wide = path.native();
    if (wide.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string text(len > 0 ? len : 0, '\0');
    if (len > 0)
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), text.data(), len, nullptr, nullptr);
    return text;
}
#endif

fs::path ResolveProfileDir(const std::string& profileArg, bool scripted, const fs::path& exeDir, bool& temporary)
{
    temporary = false;
    std::error_code ec;
    fs::path dir;
    if (!profileArg.empty())
        dir = fs::path(profileArg);
    else if (scripted)
    {
        // a test run: a folder of its own, so it never reads or writes the real profile
        fs::path base = fs::temp_directory_path(ec);
        if (ec)
            return {};
        char name[64];
#ifdef _WIN32
        snprintf(name, sizeof(name), "melonadeDS-profile-%lu-%llu", GetCurrentProcessId(), (unsigned long long)GetTickCount64());
#else
        unsigned long long ms = (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        snprintf(name, sizeof(name), "melonadeDS-profile-%ld-%llu", (long)getpid(), ms);
#endif
        dir = base / name;
        temporary = true;
    }
    else if (fs::exists(exeDir / "portable.txt", ec))
        dir = exeDir;
    else
    {
#ifdef _WIN32
        const wchar_t* appData = _wgetenv(L"APPDATA");
        if (!appData || !*appData)
            return {};
        dir = fs::path(appData) / "melonadeDS";
#else
        // the XDG config folder, ~/.config by default
        fs::path config = XdgConfigHome();
        if (config.empty())
            return {};
        dir = config / "melonadeDS";
#endif
    }
    fs::create_directories(dir, ec);
    if (!fs::is_directory(dir, ec))
        return {};
    return dir;
}

bool Settings::Load(const fs::path& dir)
{
    ProfileDir = dir;
    Stored.clear();
    std::ifstream in(File(), std::ios::binary);
    if (!in)
        return true;
    std::stringstream text;
    text << in.rdbuf();
    std::string content = text.str();
    picojson::value root;
    std::string error = ParseJson(content, root);
    if (!error.empty() || !root.is<picojson::object>())
    {
        fprintf(stderr, "settings: %s doesn't parse (%s), starting from the defaults; it's kept as settings.json.bad\n",
            PathToUtf8(File()).c_str(), error.empty() ? "not a JSON object" : error.c_str());
        KeepBadFile = true;
        return false;
    }
    Stored = root.get<picojson::object>();
    return true;
}

bool Settings::Save()
{
    if (ProfileDir.empty())
        return false;
    std::error_code ec;
    if (KeepBadFile)
    {
        fs::rename(File(), ProfileDir / "settings.json.bad", ec);
        KeepBadFile = false;
    }
    fs::path temp = ProfileDir / "settings.json.tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            fprintf(stderr, "settings: can't write %s\n", PathToUtf8(temp).c_str());
            return false;
        }
        out << picojson::value(Stored).serialize(true);
        if (!out.good())
            return false;
    }
#ifdef _WIN32
    // MoveFileEx replaces the old file in one step
    if (!MoveFileExW(temp.c_str(), File().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        fprintf(stderr, "settings: can't replace %s (error %lu)\n", PathToUtf8(File()).c_str(), GetLastError());
        return false;
    }
#else
    // rename replaces the old file in one step
    fs::rename(temp, File(), ec);
    if (ec)
    {
        fprintf(stderr, "settings: can't replace %s (%s)\n", PathToUtf8(File()).c_str(), ec.message().c_str());
        return false;
    }
#endif
    Unsaved = false;
    return true;
}

const picojson::value* Settings::Find(const std::string& key) const
{
    auto over = Overrides.find(key);
    if (over != Overrides.end())
        return &over->second;
    return FindStored(key);
}

const picojson::value* Settings::FindStored(const std::string& key) const
{
    auto stored = Stored.find(key);
    return stored != Stored.end() ? &stored->second : nullptr;
}

std::string Settings::GetString(const std::string& key, const std::string& fallback) const
{
    const picojson::value* value = Find(key);
    if (!value || value->is<picojson::null>() || value->is<picojson::object>() || value->is<picojson::array>())
        return fallback;
    // a number or a boolean as its JSON text ("4", "true")
    return value->to_str();
}

bool Settings::GetBool(const std::string& key, bool fallback) const
{
    const picojson::value* value = Find(key);
    if (!value)
        return fallback;
    if (value->is<bool>())
        return value->get<bool>();
    if (value->is<double>())
        return value->get<double>() != 0;
    if (value->is<std::string>())
    {
        const std::string& text = value->get<std::string>();
        if (text == "true" || text == "1") return true;
        if (text == "false" || text == "0") return false;
    }
    return fallback;
}

int Settings::GetInt(const std::string& key, int fallback) const
{
    const picojson::value* value = Find(key);
    if (!value)
        return fallback;
    // in int range only (a cast of one that isn't is undefined)
    if (value->is<double>())
    {
        double number = value->get<double>();
        return number > -1e9 && number < 1e9 ? (int)number : fallback;
    }
    if (value->is<std::string>())
    {
        const std::string& text = value->get<std::string>();
        char* end = nullptr;
        long long number = strtoll(text.c_str(), &end, 10);
        if (end != text.c_str() && *end == 0 && number > -1000000000LL && number < 1000000000LL)
            return (int)number;
    }
    return fallback;
}

std::vector<std::string> Settings::GetStringList(const std::string& key) const
{
    std::vector<std::string> list;
    const picojson::value* value = Find(key);
    if (value && value->is<picojson::array>())
    {
        for (const picojson::value& item : value->get<picojson::array>())
        {
            if (item.is<std::string>() && !item.get<std::string>().empty())
                list.push_back(item.get<std::string>());
        }
    }
    return list;
}

void Settings::Set(const std::string& key, const picojson::value& value, bool save)
{
    auto over = Overrides.find(key);
    if (over != Overrides.end())
    {
        over->second = value;
        return;
    }
    const picojson::value* old = FindStored(key);
    if (old && *old == value)
        return;
    Stored[key] = value;
    if (save)
        Save();
    else
        Unsaved = true;
}

void Settings::SetStored(const std::string& key, const picojson::value& value)
{
    Stored[key] = value;
}

void Settings::RenameStored(const std::string& from, const std::string& to)
{
    auto old = Stored.find(from);
    if (old == Stored.end())
        return;
    picojson::value value = old->second;
    Stored.erase(old);
    if (Stored.find(to) == Stored.end())
        Stored[to] = value;
    Unsaved = true;
}

picojson::value Settings::ParseValue(const std::string& text)
{
    if (text == "true")
        return picojson::value(true);
    if (text == "false")
        return picojson::value(false);
    char* end = nullptr;
    double number = strtod(text.c_str(), &end);
    // a JSON number can't be infinite or NaN (picojson throws on one), so "inf", "nan" and 1e999 stay text
    if (!text.empty() && end && *end == 0 && std::isfinite(number))
        return picojson::value(number);
    return picojson::value(text);
}

}
