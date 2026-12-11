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

namespace
{

enum class Kind { Rom, Folder, GbaRom, Image };

#ifndef _WIN32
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
std::vector<std::string> Globs(std::initializer_list<const char*> extensions)
{
    std::vector<std::string> globs;
    for (const char* extension : extensions)
    {
        std::string glob = "*.";
        for (const char* c = extension; *c; c++)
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

// the portal's FileChooser (KDE's or GNOME's dialog); without a portal it acts as cancelled
std::optional<std::string> ShowOpenDialog(SDL_Window* parent, const std::string& startDir, Kind kind)
{
    Portal::OpenFileOptions options;
    options.ParentWindow = ParentWindow(parent);
    options.CurrentFolder = startDir;
    const Portal::FileFilter allFiles {"All files", {"*"}};
    if (kind == Kind::Folder)
    {
        options.Title = "Choose a folder";
        options.Directory = true;
    }
    else if (kind == Kind::Image)
    {
        options.Title = "Background image";
        options.Filters = {{"Images (*.png, *.jpg, *.jpeg, *.gif, *.bmp, *.svg)", Globs({"png", "jpg", "jpeg", "gif", "bmp", "svg"})}, allFiles};
    }
    else if (kind == Kind::GbaRom)
    {
        options.Title = "GBA ROM for the GBA slot";
        options.Filters = {{"GBA games (*.gba)", Globs({"gba"})}, allFiles};
    }
    else
    {
        options.Title = "Open ROM";
        options.Filters = {{"DS games (*.nds, *.dsi, *.zip, *.7z)", Globs({"nds", "dsi", "zip", "7z"})}, allFiles};
    }
    std::optional<std::string> path = Portal::OpenFile(options, PumpWithoutInput);
    printf("file dialog: %s\n", path ? path->c_str() : "cancelled");
    return path;
}
#else
std::optional<std::string> ShowOpenDialog(SDL_Window* parent, const std::string& startDir, Kind kind)
{
    HWND owner = nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (parent && SDL_GetWindowWMInfo(parent, &info) && info.subsystem == SDL_SYSWM_WINDOWS)
        owner = info.info.win.window;

    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&dialog)) || !dialog)
        return std::nullopt;

    DWORD options = 0;
    dialog->GetOptions(&options);
    if (kind == Kind::Folder)
    {
        dialog->SetTitle(L"Choose a folder");
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
    }
    else if (kind == Kind::Image)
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
    else if (kind == Kind::GbaRom)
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
    else
    {
        const COMDLG_FILTERSPEC filters[] = {
            {L"DS games (*.nds, *.dsi, *.zip, *.7z)", L"*.nds;*.dsi;*.zip;*.7z"},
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

    std::optional<std::string> result;
    if (SUCCEEDED(dialog->Show(owner)))
    {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item)
        {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path)
            {
                result = PathToUtf8(std::filesystem::path(path));
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return result;
}
#endif

}

std::optional<std::string> OpenRomDialog(SDL_Window* parent, const std::string& startDir)
{
    return ShowOpenDialog(parent, startDir, Kind::Rom);
}

std::optional<std::string> OpenFolderDialog(SDL_Window* parent, const std::string& startDir)
{
    return ShowOpenDialog(parent, startDir, Kind::Folder);
}

std::optional<std::string> OpenGbaRomDialog(SDL_Window* parent, const std::string& startDir)
{
    // (it opens in the ROM's folder)
    std::string dir = startDir.empty() ? "" : PathToUtf8(PathFromUtf8(startDir).parent_path());
    return ShowOpenDialog(parent, dir, Kind::GbaRom);
}

std::optional<std::string> OpenImageDialog(SDL_Window* parent)
{
    return ShowOpenDialog(parent, "", Kind::Image);
}

}
