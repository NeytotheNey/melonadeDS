#include "ScreenWindows.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "ImageFile.h"
#include "PosixCompat.h"
#include "Settings.h"
#include "layout/LayoutGeometry.h"

namespace Frontend
{

namespace
{

const char* const kFitNames[] = {"aspect", "integer", "stretch"};

// Wayland doesn't let an app set or read its windows' positions (the compositor places them): there a window keeps only its size,
// and a position stored in an X11 or Windows session stays as it was
bool PositionsWork()
{
    const char* driver = SDL_GetCurrentVideoDriver();
    return !driver || strcmp(driver, "wayland") != 0;
}

// The window's icon on Linux, src/app.png (installed as the menu entry's icon); Windows takes the exe's.
void SetIcon(SDL_Window* window)
{
#ifndef _WIN32
    std::vector<melonDS::u8> rgba;
    int w = 0, h = 0;
    if (!ReadImage(FindDataFile("../icons/hicolor/256x256/apps/melonade-desktop.png", "../src/app.png"), rgba, w, h))
        return;
    if (SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(rgba.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32))
    {
        SDL_SetWindowIcon(window, icon);
        SDL_FreeSurface(icon);
    }
#endif
}

// a rect the desktop's placement made, on whole pixels (its edges rounded, so neighbors stay neighbors)
IntRect Whole(const Rect& r)
{
    int left = RoundToInt(r.X), top = RoundToInt(r.Y);
    return {left, top, RoundToInt(r.X + r.W) - left, RoundToInt(r.Y + r.H) - top};
}

// a layout's component as a screen's place
std::optional<ScreenPlace> PlaceOf(const LayoutComponent* c)
{
    if (!c)
        return std::nullopt;
    return ScreenPlace {c->Rect, c->Alpha, c->OnTop};
}

// a desktop arrangement's screens, drawn where it places them (Top and Bottom, on whole pixels, only say which are shown)
SurfaceScreens Arranged(const ScreenRects& rects)
{
    SurfaceScreens screens;
    screens.AsPlaced = true;
    screens.PlacedTop = rects.Top;
    screens.PlacedBottom = rects.Bottom;
    if (rects.Top.W > 0 && rects.Top.H > 0)
        screens.Top = ScreenPlace {Whole(rects.Top)};
    if (rects.Bottom.W > 0 && rects.Bottom.H > 0)
        screens.Bottom = ScreenPlace {Whole(rects.Bottom)};
    return screens;
}

// the variant of [choice] a together window [w] x [h] gets
UILayout TogetherLayoutFor(const LayoutChoice& choice, int w, int h)
{
    if (choice.BuiltIn == BuiltInLayout::AppDefault)
        return BuildDefaultLayout(w, h);
    return PickVariant(choice.Config.Variants, w, h, BuildDefaultLayout).Layout;
}

bool HasWideVariant(const std::vector<LayoutEntry>& entries)
{
    for (const LayoutEntry& e : entries)
    {
        if (e.Layout.WideAspect && IsKnownWideAspect(*e.Layout.WideAspect))
            return true;
    }
    return false;
}

// the desktop arrangement a built-in layout is, or Count for the app's and the custom ones
Layout ArrangementOf(BuiltInLayout layout)
{
    switch (layout)
    {
    case BuiltInLayout::Vertical: return Layout::Vertical;
    case BuiltInLayout::Horizontal: return Layout::Horizontal;
    case BuiltInLayout::TopOnly: return Layout::TopOnly;
    case BuiltInLayout::BottomOnly: return Layout::BottomOnly;
    default: return Layout::Count;
    }
}

Fit ParseFit(const std::string& name)
{
    for (int i = 0; i < (int)Fit::Count; i++)
    {
        if (name == kFitNames[i])
            return (Fit)i;
    }
    return Fit::Aspect;
}

const char* FullscreenName(Fullscreen mode)
{
    switch (mode)
    {
    case Fullscreen::Borderless: return "borderless";
    case Fullscreen::Exclusive: return "exclusive";
    default: return "off";
    }
}

Fullscreen ParseFullscreen(const std::string& name)
{
    if (name == "borderless") return Fullscreen::Borderless;
    if (name == "exclusive") return Fullscreen::Exclusive;
    return Fullscreen::Off;
}

int JsonInt(const picojson::object& object, const char* key, int fallback)
{
    auto it = object.find(key);
    // in int range (a cast of one that isn't is undefined)
    if (it == object.end() || !it->second.is<double>())
        return fallback;
    double value = it->second.get<double>();
    return value > -1e9 && value < 1e9 ? (int)value : fallback;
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

const char* FitName(Fit fit)
{
    return kFitNames[(int)fit];
}

SDL_Window* ScreenWindows::CreateMain(Settings& settings, const Options& options)
{
    Store = &settings;
    Opts = options;
    IsDetachedMode = settings.GetString("desktop_screens", "together") == "detached";
    Swap = settings.GetBool("desktop_swap_screens", false);
    FitTop = ParseFit(settings.GetString("desktop_fit_top", "aspect"));
    FitBottom = ParseFit(settings.GetString("desktop_fit_bottom", "aspect"));

    // Default sizes scale by the first monitor's DPI scale; hidden runs keep plain scale.
    float scale = (float)Opts.WindowScale;
    float dpi = 0;
    if (!Opts.Hidden && SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) == 0 && dpi > 0)
        scale *= std::max(dpi / 96.f, 1.f);
    auto scaled = [&](int size) { return (int)(size * scale + 0.5f); };
    int togetherW = Opts.DefaultShape == Layout::Horizontal ? Opts.TopW + 256 : Opts.TopW;
    int togetherH = Opts.DefaultShape == Layout::Vertical ? 192 + Opts.TopH : Opts.TopH;
    MainTogetherPlace = {};
    MainTogetherPlace.W = scaled(togetherW);
    MainTogetherPlace.H = scaled(togetherH);
    std::string full;
    LoadPlace(settings, "desktop_window", MainTogetherPlace, &full);
    MainFull = ParseFullscreen(full);
    MainDetachedPlace = {};
    MainDetachedPlace.W = scaled(Swap ? 256 : Opts.TopW);
    MainDetachedPlace.H = scaled(Swap ? 192 : Opts.TopH);
    LoadPlace(settings, "desktop_window_detached", MainDetachedPlace, nullptr);
    SecondPlace = {};
    SecondPlace.W = scaled(Swap ? Opts.TopW : 256);
    SecondPlace.H = scaled(Swap ? Opts.TopH : 192);
    full.clear();
    LoadPlace(settings, "desktop_window2", SecondPlace, &full);
    SecondFull = ParseFullscreen(full) != Fullscreen::Off;
    // the command line's places aren't fitted to the displays, so a test gets exactly the size it asked for
    bool clampMain = !Opts.MainOverride;
    if (Opts.MainOverride)
        MainTogetherPlace = MainDetachedPlace = *Opts.MainOverride;
    if (Opts.SecondOverride)
        SecondPlace = *Opts.SecondOverride;

    WindowPlace& place = MainSlot();
    int x = SDL_WINDOWPOS_CENTERED, y = SDL_WINDOWPOS_CENTERED, w, h;
    // Default size is fitted and centered on the first monitor; hidden runs keep SDL's.
    if (!ResolvePlace(place, clampMain, true, x, y, w, h) && !Opts.Hidden && !Opts.MainOverride)
        FitToDisplay(0, true, true, x, y, w, h);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (Opts.Hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN);
    if (place.Maximized && !Opts.Hidden)
        flags |= SDL_WINDOW_MAXIMIZED;
    MainWindow = SDL_CreateWindow(Title(true).c_str(), x, y, w, h, flags);
    if (MainWindow)
    {
        if (!Opts.Hidden)
            SetIcon(MainWindow);
        // The places are in pixels (stored, --window, the defaults), the window sizes in SDL's units. Those are pixels on Windows, X11
        // and sdl2-compat's Wayland, but points where the drawable is bigger than its window (Wayland's own fractional scaling with
        // SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=0, or SDL2 itself): there the places are held in points from here on, saved in pixels.
        int ww = 0, wh = 0, dw = 0, dh = 0;
        SDL_GetWindowSize(MainWindow, &ww, &wh);
        SDL_GL_GetDrawableSize(MainWindow, &dw, &dh);
        if (ww > 0 && dw > 0 && dw != ww)
        {
            PixelsPerUnit = (float)dw / ww;
            for (WindowPlace* p : {&MainTogetherPlace, &MainDetachedPlace, &SecondPlace})
            {
                p->W = std::max((int)std::lround(p->W / PixelsPerUnit), 16);
                p->H = std::max((int)std::lround(p->H / PixelsPerUnit), 16);
            }
            printf("windows: %.2f pixels a window unit, sizes saved in pixels\n", PixelsPerUnit);
            if (!place.Maximized)
                PlaceWindow(MainWindow, place, clampMain);
        }
        MarkApplied(MainWindow, place);
    }
    return MainWindow;
}

void ScreenWindows::Start(SDL_GLContext context)
{
    Context = context;
    SDL_GL_SetSwapInterval(Opts.VSync ? 1 : 0);
    CurrentInterval = Opts.VSync ? 1 : 0;
    IntervalPerContext = false;
    // the second window before the main one's fullscreen, so opening it can't take the focus from an exclusive fullscreen window
    if (IsDetachedMode && !OpenSecond())
    {
        // together after all, in the together place
        IsDetachedMode = false;
        printf("screens: together (the second window didn't open)\n");
        if (!(SDL_GetWindowFlags(MainWindow) & SDL_WINDOW_MAXIMIZED))
        {
            PlaceWindow(MainWindow, MainTogetherPlace, !Opts.MainOverride);
            MarkApplied(MainWindow, MainTogetherPlace);
        }
    }
    if (MainFull != Fullscreen::Off)
        SetFullscreen(MainWindow, MainFull);
    UpdateTitles(Stats);
}

void ScreenWindows::MarkApplied(SDL_Window* window, WindowPlace& place)
{
    SDL_GetWindowPosition(window, &place.AppliedX, &place.AppliedY);
    SDL_GetWindowSize(window, &place.AppliedW, &place.AppliedH);
    place.HasApplied = true;
}

void ScreenWindows::Close()
{
    SavePlaces();
    if (SecondWindow)
    {
        SDL_GL_MakeCurrent(MainWindow, Context);
        SDL_DestroyWindow(SecondWindow);
        SecondWindow = nullptr;
    }
}

ScreenWindows::SurfacePlan ScreenWindows::MakePlan(bool detached, bool top, int w, int h) const
{
    SurfacePlan plan;
    Layout arrangement = ArrangementOf(Choice.BuiltIn);
    if (!detached && arrangement != Layout::Count)
    {
        // the desktop's own arrangements, as the test frontend placed them
        plan.Screens = Arranged(Presenter::Place(Shape, w, h, arrangement, Fit::Aspect, Swap));
    }
    else if (!detached)
    {
        // the app's: the DS top screen in the layout's top screen rect, or in its bottom one when they're swapped (RuntimeLayoutView)
        UILayout layout = TogetherLayoutFor(Choice, w, h);
        plan.Screens.Top = PlaceOf(layout.Main.Find(Swap ? "BOTTOM_SCREEN" : "TOP_SCREEN"));
        plan.Screens.Bottom = PlaceOf(layout.Main.Find(Swap ? "TOP_SCREEN" : "BOTTOM_SCREEN"));
        plan.Screens.IsWideLayout = Choice.Config.IsWide();
        plan.Screens.AreScreensSwapped = Swap;
        plan.Background = {layout.Main.BackgroundId.value_or(""), layout.Main.GetMode()};
    }
    else
    {
        // Detached: one-screen layouts for this screen, else the screen at the window's fit.
        const std::vector<LayoutEntry>* entries = Choice.Config.Detached ? &(top ? Choice.Config.Detached->Top : Choice.Config.Detached->Bottom) : nullptr;
        const char* name = top ? "TOP_SCREEN" : "BOTTOM_SCREEN";
        if (entries && !entries->empty())
        {
            auto single = [&](int dw, int dh)
            {
                UILayout l;
                l.Main.Components = std::vector<LayoutComponent> {BuildSingleScreen(dw, dh, name)};
                return l;
            };
            UILayout layout = PickVariant(*entries, w, h, single).Layout;
            // its one screen: the window's, or whichever screen it has
            const LayoutComponent* screen = layout.Main.Find(name);
            if (!screen && layout.Main.Components)
            {
                for (const LayoutComponent& c : *layout.Main.Components)
                    screen = screen ? screen : (c.IsScreen() ? &c : nullptr);
            }
            (top ? plan.Screens.Top : plan.Screens.Bottom) = PlaceOf(screen);
            plan.Screens.IsWideLayout = HasWideVariant(*entries);
            plan.Background = {layout.Main.BackgroundId.value_or(""), layout.Main.GetMode()};
        }
        else
        {
            plan.Screens = Arranged(Presenter::Place(Shape, w, h, top ? Layout::TopOnly : Layout::BottomOnly, top ? FitTop : FitBottom));
            if (arrangement == Layout::Count)
            {
                UILayout layout = TogetherLayoutFor(Choice, w, h);
                plan.Background = {layout.Main.BackgroundId.value_or(""), layout.Main.GetMode()};
            }
        }
    }
    // the run's background over the layout's
    if (BackgroundKey)
        plan.Background.Key = *BackgroundKey;
    if (BackgroundModeOverride)
        plan.Background.Mode = *BackgroundModeOverride;
    return plan;
}

ScreenWindows::SurfacePlan ScreenWindows::MakePreviewPlan(bool detached, bool top) const
{
    // the editor's layout as it is: the DS top screen in its top screen rect (never swapped), and its background, also without a game
    SurfacePlan plan;
    const ScreenLayout& layout = Preview->Layout.Main;
    if (!detached)
    {
        plan.Screens.Top = PlaceOf(layout.Find("TOP_SCREEN"));
        plan.Screens.Bottom = PlaceOf(layout.Find("BOTTOM_SCREEN"));
    }
    else
    {
        const LayoutComponent* screen = layout.Find(top ? "TOP_SCREEN" : "BOTTOM_SCREEN");
        (top ? plan.Screens.Top : plan.Screens.Bottom) = PlaceOf(screen);
    }
    plan.Screens.IsWideLayout = Preview->IsWide;
    plan.Screens.ShowBackgroundWithoutFrame = true;
    plan.Background = {layout.BackgroundId.value_or(""), layout.GetMode()};
    return plan;
}

const ScreenWindows::SurfacePlan& ScreenWindows::Plan(int surface, int w, int h) const
{
    int i = std::clamp(surface, 0, 1);
    bool detached = IsDetached();
    // the main window shows the top screen unless they're swapped, the second one the other
    bool top = i == 0 ? MainShowsTop() : !MainShowsTop();
    // a camera window's show width shapes the desktop's own placements (Presenter::Place), not its moves
    const WideWindow* window = UsableWideWindow(Shape.Window ? &*Shape.Window : nullptr, Shape.ShownTopWidth());
    PlanKey key {detached, top, Swap, w, h, FitTop, FitBottom, Shape.TopWidth, Shape.TopMargin, Shape.TopGuard, Version,
        window ? window->ShowWidth : 0};
    if (!(key == PlanKeys[i]))
    {
        Plans[i] = Preview && Preview->Surface == i ? MakePreviewPlan(detached, top) : MakePlan(detached, top, w, h);
        PlanKeys[i] = key;
    }
    return Plans[i];
}

void ScreenWindows::SetPreview(const std::optional<LayoutPreview>& preview)
{
    Preview = preview;
    Version++;
    MainRects = SecondRects = {};
}

void ScreenWindows::SurfaceSize(int surface, int& w, int& h) const
{
    w = h = 0;
    if (SDL_Window* window = SurfaceWindow(surface))
        SDL_GL_GetDrawableSize(window, &w, &h);
}

int ScreenWindows::FocusedSurface() const
{
    SDL_Window* focused = SDL_GetKeyboardFocus();
    return SecondWindow && focused == SecondWindow ? 1 : 0;
}

std::optional<UILayout> ScreenWindows::ShownAsLayout(int surface) const
{
    int w, h;
    SurfaceSize(surface, w, h);
    Layout arrangement = ArrangementOf(Choice.BuiltIn);
    if (w <= 0 || h <= 0 || Choice.BuiltIn == BuiltInLayout::None)
        return std::nullopt;
    UILayout layout;
    std::vector<LayoutComponent> components;
    auto add = [&](const Rect& r, const char* name)
    {
        if (r.W <= 0 || r.H <= 0)
            return;
        LayoutComponent c;
        c.Rect = Whole(r);
        c.Component = name;
        components.push_back(c);
    };
    // Placed for a plain 256-wide frame; a WideMelon frame grows its top screen when drawn.
    FrameView normal;
    if (!IsDetached())
    {
        if (arrangement == Layout::Count)
            return BuildDefaultLayout(w, h);
        ScreenRects rects = Presenter::Place(normal, w, h, arrangement, Fit::Aspect, false);
        add(rects.Top, "TOP_SCREEN");
        add(rects.Bottom, "BOTTOM_SCREEN");
    }
    else
    {
        // the window's screen at its fit, as a layout without detached variants shows it
        bool top = surface == 0 ? MainShowsTop() : !MainShowsTop();
        ScreenRects rects = Presenter::Place(normal, w, h, top ? Layout::TopOnly : Layout::BottomOnly, top ? FitTop : FitBottom);
        add(top ? rects.Top : rects.Bottom, top ? "TOP_SCREEN" : "BOTTOM_SCREEN");
    }
    layout.Main.Components = std::move(components);
    return layout;
}

std::string ScreenWindows::Title(bool main) const
{
    if (!IsDetachedMode)
        return "melonadeDS";
    bool top = main ? MainShowsTop() : !MainShowsTop();
    return top ? "melonadeDS: top" : "melonadeDS: bottom";
}

void ScreenWindows::UpdateTitles(const std::string& stats)
{
    Stats = stats;
    if (MainWindow)
        SDL_SetWindowTitle(MainWindow, (Title(true) + Stats).c_str());
    if (SecondWindow)
        SDL_SetWindowTitle(SecondWindow, Title(false).c_str());
}

void ScreenWindows::RecordNormal(SDL_Window* window, WindowPlace& place)
{
    int x, y, w, h;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowSize(window, &w, &h);
    int display = SDL_GetWindowDisplayIndex(window);
    SDL_Rect bounds {0, 0, 0, 0};
    if (display < 0 || SDL_GetDisplayBounds(display, &bounds) != 0)
        display = 0;
    const char* name = SDL_GetDisplayName(display);
    place.W = w;
    place.H = h;
    if (!PositionsWork())
        return;
    place.X = x - bounds.x;
    place.Y = y - bounds.y;
    place.HasPosition = true;
    place.Global = false;
    place.Display = name ? name : "";
    place.DisplayIndex = display;
}

void ScreenWindows::Track(SDL_Window* window)
{
    if (!window || (window != MainWindow && window != SecondWindow))
        return;
    Uint32 flags = SDL_GetWindowFlags(window);
    if (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED))
        return;
    WindowPlace& place = window == MainWindow ? MainSlot() : SecondPlace;
    // a hidden window is never maximized, which says nothing about the saved place
    if (!Opts.Hidden)
    {
        bool maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
        if (maximized != place.Maximized)
            place.Keep = true;
        place.Maximized = maximized;
    }
    if (flags & SDL_WINDOW_MAXIMIZED)
        return;
    // the user moved or resized it since the frontend last placed it: the place is theirs now
    int x, y, w, h;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowSize(window, &w, &h);
    bool moved = PositionsWork() && (x != place.AppliedX || y != place.AppliedY);
    if (place.HasApplied && (moved || w != place.AppliedW || h != place.AppliedH))
        place.Keep = true;
    RecordNormal(window, place);
}

void ScreenWindows::PlaceWindow(SDL_Window* window, const WindowPlace& place, bool clamp)
{
    int x, y, w, h;
    bool bordered = !(SDL_GetWindowFlags(window) & SDL_WINDOW_BORDERLESS);
    bool positioned = ResolvePlace(place, clamp, bordered, x, y, w, h);
    if (!positioned && clamp && !Opts.Hidden)
    {
        // a default size: kept on the monitor the window is on, where it is
        SDL_GetWindowPosition(window, &x, &y);
        int display = std::max(SDL_GetWindowDisplayIndex(window), 0);
        FitToDisplay(display, bordered, false, x, y, w, h);
        positioned = true;
    }
    SDL_SetWindowSize(window, w, h);
    if (positioned && PositionsWork())
        SDL_SetWindowPosition(window, x, y);
}

namespace
{

// Picks the exclusive fullscreen mode; with Force 60 Hz, the lowest refresh that is a multiple of 60.
bool ExclusiveMode(int display, bool lock60, SDL_DisplayMode& mode)
{
    if (display < 0 || SDL_GetDesktopDisplayMode(display, &mode) != 0)
        return false;
    if (!lock60)
        return true;
    SDL_DisplayMode best {};
    bool found = false;
    int count = SDL_GetNumDisplayModes(display);
    for (int i = 0; i < count; i++)
    {
        SDL_DisplayMode candidate;
        if (SDL_GetDisplayMode(display, i, &candidate) != 0 || candidate.w != mode.w || candidate.h != mode.h || candidate.refresh_rate <= 0
            || candidate.refresh_rate % 60 != 0)
            continue;
        bool better = !found || candidate.refresh_rate < best.refresh_rate
            || (candidate.refresh_rate == best.refresh_rate && candidate.format == mode.format && best.format != mode.format);
        if (better)
        {
            best = candidate;
            found = true;
        }
    }
    if (found)
        mode = best;
    return true;
}

}

void ScreenWindows::SetFullscreen(SDL_Window* window, Fullscreen mode)
{
    // a hidden run keeps track of it, but a hidden window never takes a monitor (an exclusive mode would change the display's)
    if (Opts.Hidden)
        return;
    Uint32 flags = SDL_GetWindowFlags(window);
    if (!(flags & SDL_WINDOW_FULLSCREEN))
        Track(window);
    int result = 0;
    if (mode == Fullscreen::Exclusive)
    {
        // the monitor's own mode (or Force 60 Hz's): without one SDL picks the mode closest to the window's size
        SDL_DisplayMode displayMode;
        bool lock60 = Store->GetBool("frame_pacing_lock_60hz", false);
        if (ExclusiveMode(SDL_GetWindowDisplayIndex(window), lock60, displayMode))
        {
            SDL_SetWindowDisplayMode(window, &displayMode);
            printf("fullscreen: exclusive at %dx%d, %d Hz%s\n", displayMode.w, displayMode.h, displayMode.refresh_rate,
                lock60 ? " (Force 60 Hz)" : "");
        }
        result = SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN);
    }
    else if (mode == Fullscreen::Borderless)
        result = SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
    else
    {
        result = SDL_SetWindowFullscreen(window, 0);
        // back to the window's own place, which can be another mode's than the one it went fullscreen in
        WindowPlace& place = window == MainWindow ? MainSlot() : SecondPlace;
        if (place.Maximized)
            SDL_MaximizeWindow(window);
        else
        {
            PlaceWindow(window, place, false);
            MarkApplied(window, place);
        }
    }
    if (result != 0)
        fprintf(stderr, "fullscreen %s: %s\n", FullscreenName(mode), SDL_GetError());
}

void ScreenWindows::ToggleFullscreen(Uint32 windowId)
{
    if (SecondWindow && windowId && windowId == SDL_GetWindowID(SecondWindow))
    {
        SecondFull = !SecondFull;
        SecondPlace.Keep = true;
        SetFullscreen(SecondWindow, SecondFull ? Fullscreen::Borderless : Fullscreen::Off);
        printf("fullscreen %s window: %s\n", Title(false).c_str() + 12, SecondFull ? "borderless" : "off");
        return;
    }
    Fullscreen next = Fullscreen::Off;
    if (MainFull == Fullscreen::Off)
        next = Store->GetString("desktop_fullscreen_mode", "borderless") == "exclusive" ? Fullscreen::Exclusive : Fullscreen::Borderless;
    MainFull = next;
    // the main window's fullscreen is saved with the together place
    MainTogetherPlace.Keep = true;
    SetFullscreen(MainWindow, next);
    printf("fullscreen main window: %s\n", FullscreenName(next));
}

void ScreenWindows::ApplyExclusiveMode()
{
    if (Opts.Hidden || MainFull != Fullscreen::Exclusive)
        return;
    SDL_DisplayMode displayMode;
    bool lock60 = Store->GetBool("frame_pacing_lock_60hz", false);
    // while the window is in it, SDL changes the monitor's mode at once
    if (ExclusiveMode(SDL_GetWindowDisplayIndex(MainWindow), lock60, displayMode) && SDL_SetWindowDisplayMode(MainWindow, &displayMode) == 0)
        printf("fullscreen: exclusive at %dx%d, %d Hz%s\n", displayMode.w, displayMode.h, displayMode.refresh_rate, lock60 ? " (Force 60 Hz)" : "");
}

bool ScreenWindows::OpenSecond()
{
    if (SecondWindow)
        return true;
    // for tests: the second window doesn't open, as when SDL or the driver refuses it
    const char* fail = SDL_getenv("MELONADE_TEST_NO_SECOND_WINDOW");
    if (fail && fail[0] == '1')
    {
        fprintf(stderr, "can't open the second window: MELONADE_TEST_NO_SECOND_WINDOW is set\n");
        return false;
    }
    bool noTitle = Store->GetBool("desktop_bottom_no_title", false);
    bool onTop = Store->GetBool("desktop_bottom_on_top", false);
    int x, y, w, h;
    if (!ResolvePlace(SecondPlace, !Opts.SecondOverride, !noTitle, x, y, w, h))
    {
        // next to the main window: to its right, on the display that lands on (or the main window's), fitted to it with its title bar
        int mx, my, mw, mh;
        SDL_GetWindowPosition(MainWindow, &mx, &my);
        SDL_GetWindowSize(MainWindow, &mw, &mh);
        x = mx + mw + 16;
        y = my;
        if (!Opts.Hidden && !Opts.SecondOverride)
        {
            int display = DisplayAt(x + w / 2, y);
            if (display < 0)
            {
                // off the right edge: just inside it, on the main window's display
                display = std::max(SDL_GetWindowDisplayIndex(MainWindow), 0);
                x = INT_MAX / 2;
            }
            FitToDisplay(display, !noTitle, false, x, y, w, h);
        }
    }
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (Opts.Hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN);
    if (noTitle)
        flags |= SDL_WINDOW_BORDERLESS;
    if (onTop)
        flags |= SDL_WINDOW_ALWAYS_ON_TOP;
    if (SecondPlace.Maximized && !Opts.Hidden)
        flags |= SDL_WINDOW_MAXIMIZED;
    // Shown without focus: a new window would make an exclusive fullscreen main window minimize.
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
    // the same GL attributes as the main window's, so the same pixel format and the UI context can be made current on it
    SecondWindow = SDL_CreateWindow(Title(false).c_str(), x, y, w, h, flags);
    SDL_ResetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN);
    if (!SecondWindow)
    {
        fprintf(stderr, "can't open the second window: %s\n", SDL_GetError());
        SDL_ResetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS);
        return false;
    }
    if (!Opts.Hidden)
        SetIcon(SecondWindow);
    if (noTitle)
        SDL_SetWindowHitTest(SecondWindow, HitTest, this);
    if (SDL_GL_MakeCurrent(SecondWindow, Context) != 0)
    {
        fprintf(stderr, "the UI context doesn't go on the second window: %s\n", SDL_GetError());
        SDL_GL_MakeCurrent(MainWindow, Context);
        SDL_DestroyWindow(SecondWindow);
        SecondWindow = nullptr;
        SDL_ResetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS);
        return false;
    }
    SDL_GL_MakeCurrent(MainWindow, Context);
    MarkApplied(SecondWindow, SecondPlace);
    if (SecondFull)
        SetFullscreen(SecondWindow, Fullscreen::Borderless);
    CheckSwapIntervals();
    return true;
}

void ScreenWindows::CloseSecond()
{
    if (!SecondWindow)
        return;
    Track(SecondWindow);
    SDL_GL_MakeCurrent(MainWindow, Context);
    SDL_DestroyWindow(SecondWindow);
    SecondWindow = nullptr;
    SecondRects = {};
    SDL_ResetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS);
    SDL_GL_SetSwapInterval(Opts.VSync ? 1 : 0);
    CurrentInterval = Opts.VSync ? 1 : 0;
    IntervalPerContext = false;
}

void ScreenWindows::CheckSwapIntervals()
{
    // Detects whether swap interval is per window or per context by setting 1 on main and 0 on second.
#ifdef _WIN32
    using GetIntervalFn = int(WINAPI*)();
    auto getInterval = (GetIntervalFn)SDL_GL_GetProcAddress("wglGetSwapIntervalEXT");
#else
    // no WGL on Linux: SDL's own read back
    int (*getInterval)() = nullptr;
#endif
    SDL_GL_MakeCurrent(MainWindow, Context);
    SDL_GL_SetSwapInterval(1);
    SDL_GL_MakeCurrent(SecondWindow, Context);
    SDL_GL_SetSwapInterval(0);
    int second = getInterval ? getInterval() : SDL_GL_GetSwapInterval();
    SDL_GL_MakeCurrent(MainWindow, Context);
    int main = getInterval ? getInterval() : SDL_GL_GetSwapInterval();
    IntervalPerContext = main != 1;
    int wanted = Opts.VSync ? 1 : 0;
    SDL_GL_SetSwapInterval(wanted);
    CurrentInterval = wanted;
    printf("detached: swap interval is per %s (test: main read back %d, second %d); main %d, second 0\n",
        IntervalPerContext ? "context, set before each swap" : "window", main, second, wanted);
}

void ScreenWindows::SetInterval(int interval)
{
    if (IntervalPerContext && CurrentInterval != interval)
    {
        SDL_GL_SetSwapInterval(interval);
        CurrentInterval = interval;
    }
}

void ScreenWindows::SetVSync(bool vsync)
{
    if (vsync == Opts.VSync)
        return;
    Opts.VSync = vsync;
    // the main window's interval, with the UI context current on it
    SDL_GL_MakeCurrent(MainWindow, Context);
    SDL_GL_SetSwapInterval(vsync ? 1 : 0);
    CurrentInterval = vsync ? 1 : 0;
    // per context: the second window's swap sets 0 before it and the main one's this one again (SwapAll)
    printf("vsync: %s\n", vsync ? "on" : "off");
}

void ScreenWindows::DrawAll(Presenter& presenter, const FrameView& frame)
{
    Shape = frame;
    int w, h;
    SDL_GL_GetDrawableSize(MainWindow, &w, &h);
    const SurfacePlan& main = Plan(0, w, h);
    MainRects = presenter.Draw(frame, w, h, main.Screens, main.Background, 0);
    if (BottomOverlay && MainRects.Bottom.W > 0)
        BottomOverlay(presenter, MainRects.Bottom, w, h);
    if (MainOverlay)
        MainOverlay();
    if (SecondWindow)
    {
        SDL_GL_MakeCurrent(SecondWindow, Context);
        SDL_GL_GetDrawableSize(SecondWindow, &w, &h);
        const SurfacePlan& second = Plan(1, w, h);
        SecondRects = presenter.Draw(frame, w, h, second.Screens, second.Background, 1);
        if (BottomOverlay && SecondRects.Bottom.W > 0)
            BottomOverlay(presenter, SecondRects.Bottom, w, h);
    }
}

void ScreenWindows::SwapAll()
{
    if (SecondWindow)
    {
        // the second window first and without waiting, the UI context still current on it from DrawAll
        SetInterval(0);
        SDL_GL_SwapWindow(SecondWindow);
        SDL_GL_MakeCurrent(MainWindow, Context);
        SetInterval(Opts.VSync ? 1 : 0);
    }
    SDL_GL_SwapWindow(MainWindow);
}

void ScreenWindows::WindowShot(Presenter& presenter, const FrameView& frame, const std::string& path)
{
    // planned for the frame drawn here, as DrawAll does
    Shape = frame;
    auto shot = [&](SDL_Window* window, int surface, const std::string& file)
    {
        SDL_GL_MakeCurrent(window, Context);
        int dw, dh;
        SDL_GL_GetDrawableSize(window, &dw, &dh);
        // errors the core or an earlier draw left behind aren't this one's; the shot's own draw is checked below
        while (glGetError() != GL_NO_ERROR) {}
        const SurfacePlan& plan = Plan(surface, dw, dh);
        ScreenRects rects = presenter.Draw(frame, dw, dh, plan.Screens, plan.Background, surface, true);
        for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
            fprintf(stderr, "window shot %s: GL error 0x%x drawing the screens\n", file.c_str(), error);
        if (BottomOverlay && rects.Bottom.W > 0)
            BottomOverlay(presenter, rects.Bottom, dw, dh);
        if (window == MainWindow && MainOverlay)
            MainOverlay();
        std::vector<melonDS::u8> pixels((size_t)dw * dh * 4), flipped(pixels.size());
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glReadPixels(0, 0, dw, dh, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (int y = 0; y < dh; y++)
            memcpy(&flipped[(size_t)y * dw * 4], &pixels[(size_t)(dh - 1 - y) * dw * 4], (size_t)dw * 4);
        if (WriteBMP(file.c_str(), flipped, dw, dh))
            printf("window shot %s (%dx%d)\n", file.c_str(), dw, dh);
        else
            fprintf(stderr, "window shot %s failed\n", file.c_str());
    };
    if (!SecondWindow)
        shot(MainWindow, 0, path);
    else
    {
        std::string base = path;
        if (base.size() > 4 && _stricmp(base.c_str() + base.size() - 4, ".bmp") == 0)
            base.resize(base.size() - 4);
        bool top = MainShowsTop();
        shot(MainWindow, 0, base + (top ? "_top.bmp" : "_bottom.bmp"));
        shot(SecondWindow, 1, base + (top ? "_bottom.bmp" : "_top.bmp"));
    }
    SDL_GL_MakeCurrent(MainWindow, Context);
}

Rect ScreenWindows::BottomRect() const
{
    // where DrawAll puts it now
    int w, h;
    SDL_GL_GetDrawableSize(BottomWindow(), &w, &h);
    const SurfacePlan& plan = Plan(BottomWindow() == MainWindow ? 0 : 1, w, h);
    return RectsFor(plan.Screens, Shape.TopWidth, Shape.TopMargin, Shape.TopGuard, (float)w, Shape.Window ? &*Shape.Window : nullptr).Bottom;
}

Rect ScreenWindows::TopRect() const
{
    int w, h;
    SDL_GL_GetDrawableSize(TopWindow(), &w, &h);
    const SurfacePlan& plan = Plan(TopWindow() == MainWindow ? 0 : 1, w, h);
    return RectsFor(plan.Screens, Shape.TopWidth, Shape.TopMargin, Shape.TopGuard, (float)w, Shape.Window ? &*Shape.Window : nullptr).Top;
}

bool ScreenWindows::IsBottomScreenWide() const
{
    // The app puts the top screen in the bottom rect when swapped; desktop placements keep it wide.
    return Swap && !IsDetached() && !Preview && ArrangementOf(Choice.BuiltIn) == Layout::Count;
}

void ScreenWindows::SetDetached(bool detached)
{
    if (detached == IsDetachedMode)
        return;
    // the main window's place in the mode it leaves
    Track(MainWindow);
    if (detached)
    {
        // the second window first: when it doesn't open, nothing changes (no setting stored, the main window left as it is)
        IsDetachedMode = true;
        if (!OpenSecond())
        {
            IsDetachedMode = false;
            printf("screens: still together (the second window didn't open)\n");
            return;
        }
    }
    else
    {
        CloseSecond();
        IsDetachedMode = false;
    }
    Store->Set("desktop_screens", picojson::value(std::string(detached ? "detached" : "together")));
    // the main window takes the new mode's place, unless it's fullscreen (it gets it when it leaves) or maximized
    Uint32 flags = SDL_GetWindowFlags(MainWindow);
    if (!(flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)))
    {
        PlaceWindow(MainWindow, MainSlot(), !Opts.MainOverride);
        MarkApplied(MainWindow, MainSlot());
    }
    MainRects = SecondRects = {};
    UpdateTitles(Stats);
    printf("screens: %s\n", IsDetachedMode ? "detached" : "together");
    SavePlaces();
}

void ScreenWindows::ToggleSwap()
{
    Swap = !Swap;
    Store->Set("desktop_swap_screens", picojson::value(Swap));
    MainRects = SecondRects = {};
    UpdateTitles(Stats);
    printf("swap screens: %s\n", Swap ? "on" : "off");
}

void ScreenWindows::SetSwapped(bool swapped)
{
    if (swapped == Swap)
        return;
    Swap = swapped;
    MainRects = SecondRects = {};
    UpdateTitles(Stats);
    printf("swap screens: %s (a script's, not stored)\n", Swap ? "on" : "off");
}

void ScreenWindows::SetLayout(const LayoutChoice& choice)
{
    bool changed = !Choice.Config.Id || *Choice.Config.Id != choice.Id();
    Choice = choice;
    Version++;
    MainRects = SecondRects = {};
    if (changed)
        printf("layout: %s (%s)\n", Choice.DisplayName.c_str(), Choice.Id().c_str());
}

void ScreenWindows::SetBackgroundOverride(const std::optional<std::string>& key, const std::optional<BackgroundMode>& mode)
{
    BackgroundKey = key;
    BackgroundModeOverride = mode;
    Version++;
}

void ScreenWindows::SetFit(bool top, Fit fit)
{
    (top ? FitTop : FitBottom) = fit;
    Store->Set(top ? "desktop_fit_top" : "desktop_fit_bottom", picojson::value(std::string(FitName(fit))));
    printf("fit %s: %s\n", top ? "top" : "bottom", FitName(fit));
}

void ScreenWindows::ApplySecondStyle()
{
    if (!SecondWindow)
        return;
    bool noTitle = Store->GetBool("desktop_bottom_no_title", false);
    bool onTop = Store->GetBool("desktop_bottom_on_top", false);
    if (!SecondFull)
    {
        SDL_SetWindowBordered(SecondWindow, noTitle ? SDL_FALSE : SDL_TRUE);
        SDL_SetWindowHitTest(SecondWindow, noTitle ? HitTest : nullptr, noTitle ? this : nullptr);
    }
    SDL_SetWindowAlwaysOnTop(SecondWindow, onTop ? SDL_TRUE : SDL_FALSE);
    printf("second window: %s, %s\n", noTitle ? "no title bar" : "title bar", onTop ? "on top" : "not on top");
}

void ScreenWindows::CycleFit(Uint32 windowId)
{
    if (!IsDetached())
    {
        printf("fit: only detached screens have one (F9)\n");
        return;
    }
    bool second = windowId && windowId == SDL_GetWindowID(SecondWindow);
    bool top = second ? !MainShowsTop() : MainShowsTop();
    Fit& fit = top ? FitTop : FitBottom;
    fit = (Fit)(((int)fit + 1) % (int)Fit::Count);
    Store->Set(top ? "desktop_fit_top" : "desktop_fit_bottom", picojson::value(std::string(FitName(fit))));
    printf("fit %s: %s\n", top ? "top" : "bottom", FitName(fit));
}

void ScreenWindows::OnWindowEvent(const SDL_WindowEvent& event, bool& quit)
{
    SDL_Window* window = SDL_GetWindowFromID(event.windowID);
    if (!window || (window != MainWindow && window != SecondWindow))
        return;
    switch (event.event)
    {
    case SDL_WINDOWEVENT_CLOSE:
        if (window == MainWindow)
            quit = true;
        else
            SetDetached(false);
        break;
    case SDL_WINDOWEVENT_MOVED:
    case SDL_WINDOWEVENT_SIZE_CHANGED:
    case SDL_WINDOWEVENT_MAXIMIZED:
    case SDL_WINDOWEVENT_RESTORED:
        Track(window);
        break;
    default: break;
    }
}

void ScreenWindows::SavePlaces()
{
    if (!Store || (Opts.Hidden && !Opts.SaveHiddenPlaces))
        return;
    Track(MainWindow);
    Track(SecondWindow);
    // only places from the settings or that the user changed (WindowPlace::Keep), never the command line's
    if (!Opts.MainOverride)
    {
        if (MainTogetherPlace.Keep)
            Store->SetStored("desktop_window", PlaceJson(MainTogetherPlace, FullscreenName(MainFull), PixelsPerUnit));
        if (MainDetachedPlace.Keep)
            Store->SetStored("desktop_window_detached", PlaceJson(MainDetachedPlace, nullptr, PixelsPerUnit));
    }
    if (!Opts.SecondOverride && SecondPlace.Keep)
        Store->SetStored("desktop_window2", PlaceJson(SecondPlace, SecondFull ? "borderless" : "off", PixelsPerUnit));
    Store->Save();
}

SDL_HitTestResult ScreenWindows::HitTest(SDL_Window* window, const SDL_Point* point, void* data)
{
    // the second window without a title bar: its edges resize it, and the black bars beside the screen (or anywhere with Alt held) move it
    auto* self = static_cast<ScreenWindows*>(data);
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)
        return SDL_HITTEST_NORMAL;
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    const int edge = 6;
    bool left = point->x < edge, right = point->x >= w - edge, top = point->y < edge, bottom = point->y >= h - edge;
    if (top && left) return SDL_HITTEST_RESIZE_TOPLEFT;
    if (top && right) return SDL_HITTEST_RESIZE_TOPRIGHT;
    if (bottom && left) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    if (top) return SDL_HITTEST_RESIZE_TOP;
    if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
    if (left) return SDL_HITTEST_RESIZE_LEFT;
    if (right) return SDL_HITTEST_RESIZE_RIGHT;
    if (SDL_GetModState() & KMOD_ALT)
        return SDL_HITTEST_DRAGGABLE;
    // the rects are in drawable pixels, the point in window ones
    int dw, dh;
    SDL_GL_GetDrawableSize(window, &dw, &dh);
    float px = point->x * (float)dw / std::max(w, 1), py = point->y * (float)dh / std::max(h, 1);
    const ScreenRects& rects = self->SecondRects;
    const Rect& r = rects.Top.W > 0 ? rects.Top : rects.Bottom;
    if (r.W > 0 && (px < r.X || px >= r.X + r.W || py < r.Y || py >= r.Y + r.H))
        return SDL_HITTEST_DRAGGABLE;
    return SDL_HITTEST_NORMAL;
}

}
