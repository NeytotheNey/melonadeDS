#include "WindowPlaces.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Settings.h"

namespace Frontend
{

namespace
{


int JsonInt(const picojson::object& object, const char* key, int fallback)
{
    auto it = object.find(key);
    // in int range (a cast of one that isn't is undefined)
    if (it == object.end() || !it->second.is<double>())
        return fallback;
    double value = it->second.get<double>();
    return value > -1e9 && value < 1e9 ? (int)value : fallback;
}

// the display a stored place was on: the one with its name (its index first, for two of the same name), else its index, else the first
int FindDisplay(const WindowPlace& place)
{
    int count = SDL_GetNumVideoDisplays();
    if (count <= 0)
        return 0;
    auto nameIs = [&](int index)
    {
        const char* name = SDL_GetDisplayName(index);
        return name && place.Display == name;
    };
    if (!place.Display.empty())
    {
        if (place.DisplayIndex >= 0 && place.DisplayIndex < count && nameIs(place.DisplayIndex))
            return place.DisplayIndex;
        for (int i = 0; i < count; i++)
        {
            if (nameIs(i))
                return i;
        }
    }
    return place.DisplayIndex >= 0 && place.DisplayIndex < count ? place.DisplayIndex : 0;
}

bool PointOnADisplay(int x, int y)
{
    for (int i = 0; i < SDL_GetNumVideoDisplays(); i++)
    {
        SDL_Rect bounds;
        SDL_Point point {x, y};
        if (SDL_GetDisplayBounds(i, &bounds) == 0 && SDL_PointInRect(&point, &bounds))
            return true;
    }
    return false;
}

// The frame Windows puts around a bordered window's client area; 0 for borderless.
void FrameInsets(int display, bool bordered, int& left, int& top, int& right, int& bottom)
{
    left = top = right = bottom = 0;
#ifndef _WIN32
    // the window manager draws the frame on Linux, and SDL can't know its size before the window is shown: none
    return;
#else
    if (!bordered)
        return;
    float dpi = 0;

    if (SDL_GetDisplayDPI(display, &dpi, nullptr, nullptr) != 0 || dpi <= 0)
        dpi = 96;
    RECT rect {0, 0, 100, 100};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (!AdjustWindowRectExForDpi(&rect, style, FALSE, 0, (UINT)(dpi + 0.5f)))
        AdjustWindowRectEx(&rect, style, FALSE, 0);
    left = -rect.left;
    top = -rect.top;
    right = rect.right - 100;
    bottom = rect.bottom - 100;
#endif
}

}

// a stored place (desktop_window, desktop_window_detached, desktop_window2); false when there's none or it's broken
bool LoadPlace(const Settings& settings, const char* key, WindowPlace& place, std::string* fullscreen)
{
    const picojson::value* value = settings.FindStored(key);
    if (!value || !value->is<picojson::object>())
        return false;
    const picojson::object& object = value->get<picojson::object>();
    int w = JsonInt(object, "w", 0), h = JsonInt(object, "h", 0);
    if (w < 16 || h < 16 || w > 16384 || h > 16384)
        return false;
    place = {};
    place.W = w;
    place.H = h;
    if (object.count("x") && object.count("y"))
    {
        const int none = -2000000000;
        int x = JsonInt(object, "x", none), y = JsonInt(object, "y", none);
        if (x != none && y != none)
        {
            place.X = x;
            place.Y = y;
            place.HasPosition = true;
        }
    }
    auto display = object.find("display");
    if (display != object.end() && display->second.is<std::string>())
        place.Display = display->second.get<std::string>();
    place.DisplayIndex = JsonInt(object, "display_index", 0);
    auto maximized = object.find("maximized");
    place.Maximized = maximized != object.end() && maximized->second.is<bool>() && maximized->second.get<bool>();
    auto full = object.find("fullscreen");
    if (fullscreen && full != object.end() && full->second.is<std::string>())
        *fullscreen = full->second.get<std::string>();
    place.Keep = true;
    return true;
}

// [pixelsPerUnit]: the size is held in window units and saved in pixels
picojson::value PlaceJson(const WindowPlace& place, const char* fullscreen, float pixelsPerUnit)
{
    picojson::object object;
    object["w"] = picojson::value((double)std::lround(place.W * pixelsPerUnit));
    object["h"] = picojson::value((double)std::lround(place.H * pixelsPerUnit));
    if (place.HasPosition)
    {
        object["x"] = picojson::value((double)place.X);
        object["y"] = picojson::value((double)place.Y);
        object["display"] = picojson::value(place.Display);
        object["display_index"] = picojson::value((double)place.DisplayIndex);
    }
    object["maximized"] = picojson::value(place.Maximized);
    if (fullscreen)
        object["fullscreen"] = picojson::value(std::string(fullscreen));
    return picojson::value(object);
}

int DisplayAt(int x, int y)
{
    for (int i = 0; i < SDL_GetNumVideoDisplays(); i++)
    {
        SDL_Rect bounds;
        SDL_Point point {x, y};
        if (SDL_GetDisplayBounds(i, &bounds) == 0 && SDL_PointInRect(&point, &bounds))
            return i;
    }
    return -1;
}

// Fits a client rect into [display]'s usable area with its frame; [center] centers it.
void FitToDisplay(int display, bool bordered, bool center, int& x, int& y, int& w, int& h)
{
    SDL_Rect usable {0, 0, 0, 0};
    if (SDL_GetDisplayUsableBounds(display, &usable) != 0 && SDL_GetDisplayBounds(display, &usable) != 0)
        return;
    if (usable.w <= 0 || usable.h <= 0)
        return;
    int left, top, right, bottom;
    FrameInsets(display, bordered, left, top, right, bottom);
    int maxW = std::max(usable.w - left - right, 16), maxH = std::max(usable.h - top - bottom, 16);
    w = std::min(w, maxW);
    h = std::min(h, maxH);
    if (center)
    {
        x = usable.x + left + (maxW - w) / 2;
        y = usable.y + top + (maxH - h) / 2;
    }
    else
    {
        x = std::clamp(x, usable.x + left, usable.x + left + maxW - w);
        y = std::clamp(y, usable.y + top, usable.y + top + maxH - h);
    }
}

// A place's window rect; [clamp] fits it on screen; false when it has no position.
bool ResolvePlace(const WindowPlace& place, bool clamp, bool bordered, int& x, int& y, int& w, int& h)
{
    w = place.W;
    h = place.H;
    if (!place.HasPosition)
        return false;
    if (place.Global)
    {
        x = place.X;
        y = place.Y;
        return true;
    }
    int display = FindDisplay(place);
    SDL_Rect bounds {0, 0, 0, 0};
    SDL_GetDisplayBounds(display, &bounds);
    x = bounds.x + place.X;
    y = bounds.y + place.Y;
    if (clamp)
    {
        int left, top, right, bottom;
        FrameInsets(display, bordered, left, top, right, bottom);
        bool foundByName = place.Display.empty() || (SDL_GetDisplayName(display) && place.Display == SDL_GetDisplayName(display));
        bool titleShown = PointOnADisplay(x + w / 2, y - top / 2 - 1) && PointOnADisplay(x + std::min(w, 64) / 2, y - top / 2 - 1);
        FitToDisplay(display, bordered, !foundByName || !titleShown, x, y, w, h);
    }
    return true;
}

bool ParseWindowSpec(const std::string& spec, WindowPlace& place)
{
    int values[4];
    int count = sscanf(spec.c_str(), "%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3]);
    if ((count != 2 && count != 4) || values[0] < 16 || values[1] < 16)
        return false;
    place = {};
    place.W = values[0];
    place.H = values[1];
    if (count == 4)
    {
        place.X = values[2];
        place.Y = values[3];
        place.HasPosition = place.Global = true;
    }
    return true;
}

}
