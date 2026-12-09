#include "FileDialog.h"

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#include <SDL_syswm.h>
#else
#include <cstdio>
#endif

#include "Settings.h"

namespace Frontend
{

namespace
{

enum class Kind { Rom, Folder, GbaRom, Image };

#ifndef _WIN32
// no file dialog on Linux: it acts as cancelled (a ROM or folder goes on the command line or in settings.json instead)
std::optional<std::string> ShowOpenDialog(SDL_Window* parent, const std::string& startDir, Kind kind)
{
    fprintf(stderr, "file dialog: not available on Linux\n");
    return std::nullopt;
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
