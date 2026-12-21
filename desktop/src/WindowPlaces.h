// Saved window places and fitting them to the displays: free functions with no window state.
#pragma once

#include <string>

#include "ScreenWindows.h"
#include "picojson/picojson.h"

namespace Frontend
{

bool LoadPlace(const Settings& settings, const char* key, WindowPlace& place, std::string* fullscreen);
picojson::value PlaceJson(const WindowPlace& place, const char* fullscreen, float pixelsPerUnit);
int DisplayAt(int x, int y);
void FitToDisplay(int display, bool bordered, bool center, int& x, int& y, int& w, int& h);
bool ResolvePlace(const WindowPlace& place, bool clamp, bool bordered, int& x, int& y, int& w, int& h);

}
