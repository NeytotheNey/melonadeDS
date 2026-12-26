#include "FileDialog.h"

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#include <SDL_syswm.h>
#else
#include <SDL_syswm.h>

#include <cctype>
#include <cstdio>
#include <vector>

#include "Portal.h"
#endif

#include "Settings.h"

namespace Frontend
{

#ifndef _WIN32
namespace
{

// the portal names an X11 parent as x11:<hex id>; a Wayland one needs xdg-foreign, which SDL2 doesn't give, so there the dialog has none
std::string ParentWindow(SDL_Window* window)
{
#ifdef SDL_VIDEO_DRIVER_X11
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!window || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11)
        return "";
    char text[32];
    snprintf(text, sizeof(text), "x11:%lx", (unsigned long)info.info.x11.window);
    return text;
#else
    return "";
#endif
}

// While the dialog is open the window keeps answering the compositor and drops presses, text and motion, as Windows disables a modal
// dialog's owner; releases and stick positions stay, so nothing is left held. False when the app is asked to quit (left queued for it).
bool PumpWithoutInput()
{
    static const SDL_EventType DROPPED[][2] = {
        {SDL_KEYDOWN, SDL_KEYDOWN},
        {SDL_TEXTEDITING, SDL_TEXTINPUT},
        {SDL_MOUSEMOTION, SDL_MOUSEBUTTONDOWN},
        {SDL_MOUSEWHEEL, SDL_MOUSEWHEEL},
        {SDL_JOYBUTTONDOWN, SDL_JOYBUTTONDOWN},
        {SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONDOWN},
        {SDL_CONTROLLERTOUCHPADDOWN, SDL_CONTROLLERTOUCHPADMOTION},
        {SDL_CONTROLLERSENSORUPDATE, SDL_CONTROLLERSENSORUPDATE},
        {SDL_FINGERDOWN, SDL_FINGERDOWN},
        {SDL_FINGERMOTION, SDL_FINGERMOTION},
        {SDL_DOLLARGESTURE, SDL_MULTIGESTURE},
    };
    SDL_PumpEvents();
    for (const auto& range : DROPPED)
        SDL_FlushEvents(range[0], range[1]);
    return SDL_PeepEvents(nullptr, 0, SDL_PEEKEVENT, SDL_QUIT, SDL_QUIT) <= 0;
}

// each letter as [xX], so any mix of cases matches, as on Windows
std::vector<std::string> Globs(const std::vector<std::string>& extensions)
{
    std::vector<std::string> globs;
    for (const std::string& extension : extensions)
    {
        std::string glob = "*.";
        for (const char* c = extension.c_str(); *c; c++)
        {
            if (isalpha((unsigned char)*c))
                glob += std::string("[") + (char)tolower((unsigned char)*c) + (char)toupper((unsigned char)*c) + "]";
            else
                glob += *c;
        }
        globs.push_back(glob);
    }
    return globs;
}

}

bool ShowPickDialog(SDL_Window* parent, const std::string& startDir, PickKind kind, std::optional<std::string>& path)
{
    const PickText& text = PickTextFor(kind);
    Portal::OpenFileOptions options;
    options.ParentWindow = ParentWindow(parent);
    options.CurrentFolder = startDir;
    options.Title = text.Title;
    options.Directory = text.Extensions.empty();
    if (!options.Directory)
        options.Filters = {{text.Filter, Globs(text.Extensions)}, {"All files", {"*"}}};
    bool hasOpened = Portal::OpenFile(options, PumpWithoutInput, path);
    printf("file dialog: %s\n", path ? path->c_str() : hasOpened ? "cancelled" : "none could open");
    return hasOpened;
}
#else
bool ShowPickDialog(SDL_Window* parent, const std::string& startDir, PickKind kind, std::optional<std::string>& path)
{
    HWND owner = nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (parent && SDL_GetWindowWMInfo(parent, &info) && info.subsystem == SDL_SYSWM_WINDOWS)
        owner = info.info.win.window;

    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&dialog)) || !dialog)
        return true;

    DWORD options = 0;
    dialog->GetOptions(&options);
    // nothing in Windows' recent files, as a portable copy writes only in its own folder
    options |= FOS_DONTADDTORECENT;
    if (kind == PickKind::Folder)
    {
        dialog->SetTitle(L"Choose a folder");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
    }
    else if (kind == PickKind::Image)
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"Images (*.png, *.jpg, *.jpeg, *.gif, *.bmp, *.svg)", L"*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.svg"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"Background image");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    else if (kind == PickKind::GbaRom)
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"GBA games (*.gba)", L"*.gba"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"GBA ROM for the GBA slot");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    else if (kind == PickKind::Cheats)
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"Cheat databases (*.xml, *.dat)", L"*.xml;*.dat"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"Import cheats");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    else if (kind == PickKind::GbaCheats)
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"GBA cheat files (*.cheats, *.cht)", L"*.cheats;*.cht"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"Import cheat file");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    else
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"DS and GBA games (*.nds, *.dsi, *.gba, *.zip, *.7z)", L"*.nds;*.dsi;*.gba;*.zip;*.7z"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
        dialog->SetTitle(L"Open ROM");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }
    if (!startDir.empty())
    {
        IShellItem* folder = nullptr;
        std::wstring wide = PathFromUtf8(startDir).wstring();
        if (SUCCEEDED(SHCreateItemFromParsingName(wide.c_str(), nullptr, IID_IShellItem, (void**)&folder)) && folder)
        {
            dialog->SetFolder(folder);
            folder->Release();
        }
    }

    if (SUCCEEDED(dialog->Show(owner)))
    {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item)
        {
            PWSTR name = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)) && name)
            {
                path = PathToUtf8(std::filesystem::path(name));
                CoTaskMemFree(name);
            }
            item->Release();
        }
    }
    dialog->Release();
    return true;
}
#endif

const PickText& PickTextFor(PickKind kind)
{
    static const PickText texts[] = {
        {"Open ROM", "DS and GBA games (*.nds, *.dsi, *.gba, *.zip, *.7z)", {"nds", "dsi", "gba", "zip", "7z"}},
        {"Choose a folder", "", {}},
        {"GBA ROM for the GBA slot", "GBA games (*.gba)", {"gba"}},
        {"Background image", "Images (*.png, *.jpg, *.jpeg, *.gif, *.bmp, *.svg)", {"png", "jpg", "jpeg", "gif", "bmp", "svg"}},
        {"Import cheats", "Cheat databases (*.xml, *.dat)", {"xml", "dat"}},
        {"Import cheat file", "GBA cheat files (*.cheats, *.cht)", {"cheats", "cht"}},
    };
    return texts[(int)kind];
}

}
