#include "Fonts.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fontconfig/fontconfig.h>

#include <fstream>
#include <iterator>
#include <map>
#endif

#include <cstdio>
#include <string>

#include "Resources.h"
#include "Settings.h"

namespace Ui
{

#ifndef _WIN32
// Linux has no resources in the executable: the same files, from the install's share/melonadeDS/fonts or the source tree (FindDataFile)
bool LoadResource(int id, std::vector<unsigned char>& out)
{
    const char* file = id == IDR_FONT_REGULAR ? "fonts/roboto/Roboto-Regular.ttf"
        : id == IDR_FONT_MEDIUM ? "fonts/roboto/Roboto-Medium.ttf"
        : id == IDR_FONT_ICONS ? "fonts/material-symbols/MaterialSymbolsOutlined-subset.ttf"
        : id == IDR_FONT_JERSEY ? "fonts/jersey10/Jersey10-Regular.ttf"
        : id == IDR_FONT_MONO ? "fonts/jetbrains-mono/JetBrainsMono-Regular.ttf" : nullptr;
    if (!file)
        return false;
    std::filesystem::path path = Frontend::FindDataFile(file, file);
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        fprintf(stderr, "ui: can't read %s\n", path.c_str());
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}
#else
// the fonts are in the exe (resources.rc), so the shipped folder stays the exe and SDL2.dll
bool LoadResource(int id, std::vector<unsigned char>& out)
{
    HRSRC info = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10)); // RT_RCDATA
    HGLOBAL handle = info ? ::LoadResource(nullptr, info) : nullptr;
    const void* data = handle ? LockResource(handle) : nullptr;
    DWORD size = info ? SizeofResource(nullptr, info) : 0;
    if (!data || size == 0)
        return false;
    out.assign((const unsigned char*)data, (const unsigned char*)data + size);
    return true;
}
#endif

ImFont* AddFont(std::vector<unsigned char>& data, const char* name, bool wholeAdvance)
{
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.PixelSnapH = wholeAdvance;
    snprintf(config.Name, sizeof(config.Name), "%s", name);
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data.data(), (int)data.size(), 18.0f, &config);
}

void MergeFont(std::vector<unsigned char>& data, const char* name, float scale)
{
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.MergeMode = true;
    config.PixelSnapH = true;
    config.ExtraSizeScale = scale;
    snprintf(config.Name, sizeof(config.Name), "%s", name);
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data.data(), (int)data.size(), 18.0f, &config);
}

// Windows CJK fonts are merged and mapped, not shipped; without them those titles show as boxes.
#ifdef _WIN32
void AddFallbacks(const std::vector<const wchar_t*>& files, float scale, std::vector<std::pair<HANDLE, const void*>>& mapped)
{
    wchar_t windows[MAX_PATH];
    if (!GetWindowsDirectoryW(windows, MAX_PATH))
        return;
    for (const wchar_t* file : files)
    {
        std::wstring path = std::wstring(windows) + L"\\Fonts\\" + file;
        HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            continue;
        LARGE_INTEGER size {};
        GetFileSizeEx(handle, &size);
        HANDLE mapping = CreateFileMappingW(handle, nullptr, PAGE_READONLY, 0, 0, nullptr);
        CloseHandle(handle);
        const void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
        if (!view)
        {
            if (mapping)
                CloseHandle(mapping);
            continue;
        }
        mapped.emplace_back(mapping, view);
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.MergeMode = true;
        config.ExtraSizeScale = scale;
        snprintf(config.Name, sizeof(config.Name), "%ls", file);
        ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<void*>(view), (int)size.QuadPart, 18.0f, &config);
    }
}
#else
// Linux: fontconfig's font for Japanese, Korean and Simplified Chinese in that order (as the Windows files above), at [weight]
// (FC_WEIGHT_REGULAR, FC_WEIGHT_MEDIUM), Noto Sans CJK first, merged and mapped as on Windows. fontconfig's best first, and the first
// one with the language that ImGui's stb_truetype reads: a static outline face (no bitmap font, no variable font, whose CFF2 it can't
// read, and no named instance of one, whose FC_INDEX holds the instance above bit 16)
void AddFallbacks(int weight, const char* label, float scale, std::vector<std::pair<void*, size_t>>& mapped)
{
    if (!FcInit())
        return;
    const char* const langs[][2] = {{"ja", "Noto Sans CJK JP"}, {"ko", "Noto Sans CJK KR"}, {"zh-cn", "Noto Sans CJK SC"}};
    std::map<std::string, std::pair<void*, size_t>> files;
    std::string added;
    for (const auto& [lang, preferred] : langs)
    {
        FcPattern* pattern = FcPatternCreate();
        FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)preferred);
        FcPatternAddString(pattern, FC_FAMILY, (const FcChar8*)"sans-serif");
        FcPatternAddString(pattern, FC_LANG, (const FcChar8*)lang);
        FcPatternAddInteger(pattern, FC_WEIGHT, weight);
        FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
        FcDefaultSubstitute(pattern);
        FcResult result;
        FcFontSet* fonts = FcFontSort(nullptr, pattern, FcFalse, nullptr, &result);
        FcPatternDestroy(pattern);
        for (int i = 0; fonts && i < fonts->nfont; i++)
        {
            FcPattern* font = fonts->fonts[i];
            FcChar8* file = nullptr;
            FcLangSet* langSet = nullptr;
            int index = 0;
            FcBool outline = FcFalse, variable = FcFalse;
            if (FcPatternGetString(font, FC_FILE, 0, &file) != FcResultMatch || FcPatternGetLangSet(font, FC_LANG, 0, &langSet) != FcResultMatch
                || FcLangSetHasLang(langSet, (const FcChar8*)lang) == FcLangDifferentLang
                || FcPatternGetBool(font, FC_OUTLINE, 0, &outline) != FcResultMatch || !outline
                || FcPatternGetInteger(font, FC_INDEX, 0, &index) != FcResultMatch || (index >> 16) != 0)
                continue;
            FcPatternGetBool(font, FC_VARIABLE, 0, &variable);
            if (variable)
                continue;
            std::string path = (const char*)file;
            auto it = files.find(path);
            if (it == files.end())
            {
                std::pair<void*, size_t> view {nullptr, 0};
                int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
                struct stat st {};
                if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0)
                {
                    void* at = mmap(nullptr, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
                    if (at != MAP_FAILED)
                    {
                        view = {at, (size_t)st.st_size};
                        mapped.push_back(view);
                    }
                }
                if (fd >= 0)
                    close(fd);
                it = files.emplace(path, view).first;
            }
            if (!it->second.first)
                continue;
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            config.MergeMode = true;
            config.ExtraSizeScale = scale;
            config.FontNo = index;
            snprintf(config.Name, sizeof(config.Name), "%s %s", lang, path.substr(path.rfind('/') + 1).c_str());
            // one stb_truetype still can't read (a variable font's default instance in CFF2 passes the checks above) is left out and the
            // next one tried; ImGui logs it as an error instead of asserting
            ImGuiIO& io = ImGui::GetIO();
            bool assertOn = io.ConfigErrorRecoveryEnableAssert;
            io.ConfigErrorRecoveryEnableAssert = false;
            ImFont* merged = io.Fonts->AddFontFromMemoryTTF(it->second.first, (int)it->second.second, 18.0f, &config);
            io.ConfigErrorRecoveryEnableAssert = assertOn;
            if (!merged)
                continue;
            added += std::string(added.empty() ? "" : ", ") + lang + " " + path + ":" + std::to_string(index);
            break;
        }
        if (fonts)
            FcFontSetDestroy(fonts);
    }
    printf("ui: CJK fallback fonts (%s): %s\n", label, added.empty() ? "none found" : added.c_str());
}
#endif

}
