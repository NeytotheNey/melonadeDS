// The main window plus an optional second one for detached screens; only the main one waits for vsync.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include <SDL.h>

#include "Presenter.h"
#include "layout/LayoutEditing.h"
#include "layout/Layouts.h"

namespace Frontend
{

class Settings;

enum class Fullscreen { Off, Borderless, Exclusive };

// A window's normal place; the monitor is found again by name and index.
struct WindowPlace
{
    int W = 0, H = 0;
    int X = 0, Y = 0;
    bool HasPosition = false; // without one: centered (the main window) or next to the main window (the second one)
    bool Global = false;      // X and Y are desktop coordinates (--window), not relative to a display
    std::string Display;
    int DisplayIndex = 0;
    bool Maximized = false;
    // Saved on exit only if from settings or the user changed it, so run options do not leak into settings.
    bool Keep = false;
    // the window's rect as the frontend last set it, to tell the user's moves from its own
    bool HasApplied = false;
    int AppliedX = 0, AppliedY = 0, AppliedW = 0, AppliedH = 0;
};

// --window W,H[,X,Y]
bool ParseWindowSpec(const std::string& spec, WindowPlace& place);
const char* FitName(Fit fit);

class ScreenWindows
{
public:
    struct Options
    {
        bool Hidden = false;
        bool VSync = false;
        int WindowScale = 2;
        // Top screen size in DS pixels and the closest desktop arrangement, for default window sizes.
        int TopW = 256, TopH = 192;
        Layout DefaultShape = Layout::Vertical;
        // --window and --window2: places for this run, never saved
        std::optional<WindowPlace> MainOverride, SecondOverride;
        // a hidden run leaves the saved places alone unless this asks (--save-window-places, for tests); it never applies fullscreen
        bool SaveHiddenPlaces = false;
    };

    // Reads settings and makes the main window; the GL context is made on it afterwards.
    SDL_Window* CreateMain(Settings& settings, const Options& options);
    // with the UI context made (and current on the main window): the main window's fullscreen, and the second window when detached
    void Start(SDL_GLContext context);
    // the places saved and the second window closed; the main window is left to the caller, which destroys its context first
    void Close();

    SDL_Window* Main() const { return MainWindow; }
    bool IsDetached() const { return SecondWindow != nullptr; }
    // how many windows draw now, the Presenter surfaces they draw through (the main window is 0, the second one 1)
    int SurfaceCount() const { return SecondWindow ? 2 : 1; }
    bool IsSwapped() const { return Swap; }

    // together <-> detached, saved as desktop_screens
    void SetDetached(bool detached);
    // A one-screen game (GBA) shows its picture alone in the main window: the second window is closed until it's off again, and no setting changes.
    void SetOneScreen(bool oneScreen);
    void ToggleSwap();
    // the swap a Lua script asks for (melon.screen.swap), not stored: desktop_swap_screens stays the player's
    void SetSwapped(bool swapped);
    // The layout the windows show, and the run's background override.
    void SetLayout(const LayoutChoice& choice);
    const LayoutChoice& GetLayout() const { return Choice; }
    void SetBackgroundOverride(const std::optional<std::string>& key, const std::optional<BackgroundMode>& mode);
    // the layout editor's layout in the window it edits, over the layout in use and the run's background, until it's taken away (none)
    void SetPreview(const std::optional<LayoutPreview>& preview);
    // The window a surface draws, its drawable size, and the focused window's surface.
    SDL_Window* SurfaceWindow(int surface) const { return surface == 1 ? SecondWindow : surface == 0 ? MainWindow : nullptr; }
    void SurfaceSize(int surface, int& w, int& h) const;
    int FocusedSurface() const;
    // What the layout shows in [surface] now, as a base for a new layout; none for a custom layout.
    std::optional<UILayout> ShownAsLayout(int surface) const;
    // the fit of the top or the bottom screen when detached (the settings)
    void SetFit(bool top, Fit fit);
    // the second window's title bar and always-on-top again from desktop_bottom_no_title and desktop_bottom_on_top
    void ApplySecondStyle();
    // the fit of the screen the window [windowId] shows (0: the main window); detached, or a one-screen game's picture
    void CycleFit(Uint32 windowId);
    // Fullscreen on or off for [windowId]; the second window is always borderless.
    void ToggleFullscreen(Uint32 windowId);
    // the main window's state now, also when the desktop's own window menu changed it
    bool IsFullscreen() const;
    // a fullscreen main window goes to the other mode (desktop_fullscreen_mode changed)
    void ApplyFullscreenMode();

    // a window event: CLOSE of the main window sets [quit], of the second one goes back to together; moves and resizes are remembered
    void OnWindowEvent(const SDL_WindowEvent& event, bool& quit);

    // Draws [frame] into each window, calls [afterDraw], then shows the second window then the main.
    template <typename AfterDraw> void Present(Presenter& presenter, const FrameView& frame, AfterDraw afterDraw)
    {
        DrawAll(presenter, frame);
        afterDraw();
        SwapAll();
    }
    // --window-shot: one file when together, _top and _bottom files when detached.
    void WindowShot(Presenter& presenter, const FrameView& frame, const std::string& path);

    // The window showing the bottom screen and its rect in drawable pixels.
    SDL_Window* BottomWindow() const { return (IsDetached() && !Swap) ? SecondWindow : MainWindow; }
    Rect BottomRect() const;
    // The same for the top screen.
    SDL_Window* TopWindow() const { return (IsDetached() && Swap) ? SecondWindow : MainWindow; }
    Rect TopRect() const;
    // whether the DS bottom screen is in the wide rect (the app's layouts swapped, together), which keeps the WideMelon camera at 1x
    bool IsBottomScreenWide() const;
    // the frame shape (top screen width and margin) BottomRect assumes before the first frame is drawn; the default without a game
    void SetFrameShape(const FrameView& frame) { Shape = frame; }

    // the titles: [stats] after the main window's name
    void UpdateTitles(const std::string& stats);

    // the main window waits for vsync (frame_pacing_vsync), changed while running
    void SetVSync(bool vsync);
    // the main window's exclusive fullscreen mode again, while it's in one (frame_pacing_lock_60hz changed)
    void ApplyExclusiveMode();
    // drawn into the main window after the game, in each present and window shot (the menus); none while it's empty
    std::function<void()> MainOverlay;
    // drawn into the second window after the game, with its drawable's size (the launch card's half)
    std::function<void(int w, int h)> SecondOverlay;
    // drawn over the bottom screen in whichever window shows it, before the menus (the touch cursor): its rect, and the drawable's size
    std::function<void(Presenter& presenter, const Rect& bottom, int w, int h)> BottomOverlay;

private:
    // what a window shows: its screens' places and its background
    struct SurfacePlan
    {
        SurfaceScreens Screens;
        SurfaceBackground Background;
    };
    // what it was made for, so it's only made again (with the vectors a variant pick copies) when one of these changes
    struct PlanKey
    {
        bool Detached = false, Top = false, Swap = false;
        int W = -1, H = -1;
        Fit FitTop = Fit::Aspect, FitBottom = Fit::Aspect;
        int TopWidth = 0, TopMargin = 0, OneScreenHeight = 0;
        MelonDSAndroid::FrameGuard TopGuard {};
        int Version = -1;
        int WindowShowWidth = 0, WindowShowHeight = 0;

        bool operator==(const PlanKey&) const = default;
    };

    void DrawAll(Presenter& presenter, const FrameView& frame);
    // a picture without a game's frame leaves the shape planned for the game that starts
    void TakeShape(const FrameView& frame) { if (frame.IsValid()) Shape = frame; }
    void SwapAll();
    bool MainShowsTop() const { return !Swap; }
    // the plan for the main window (0) or the second one (1) at a drawable w x h
    const SurfacePlan& Plan(int surface, int w, int h) const;
    SurfacePlan MakePlan(bool detached, bool top, int w, int h) const;
    SurfacePlan MakePreviewPlan(bool detached, bool top) const;

    // false when it can't (MELONADE_TEST_NO_SECOND_WINDOW=1 makes it fail, for tests)
    bool OpenSecond();
    void CloseSecond();
    // the second window didn't open: together after all, in the together place
    void FallBackToTogether();
    void MarkApplied(SDL_Window* window, WindowPlace& place);
    // the place to use for a window: the override, the stored one, or the default size
    WindowPlace& MainSlot() { return IsDetachedMode ? MainDetachedPlace : MainTogetherPlace; }
    void PlaceWindow(SDL_Window* window, const WindowPlace& place, bool clamp);
    void RecordNormal(SDL_Window* window, WindowPlace& place);
    void Track(SDL_Window* window);
    void SetFullscreen(SDL_Window* window, Fullscreen mode);
    void SetMainFullscreen(Fullscreen mode);
    // MainFull after the window manager changed the window's state, which only SDL's flags show
    void SyncMainFullscreen();
    // the way desktop_fullscreen_mode asks for
    Fullscreen WantedFullscreen() const;
    void CheckSwapIntervals();
    void SetInterval(int interval);
    void SavePlaces();
    void SaveFits();
    std::string Title(bool main) const;
    static SDL_HitTestResult HitTest(SDL_Window* window, const SDL_Point* point, void* data);

    Settings* Store = nullptr;
    Options Opts;
    SDL_Window* MainWindow = nullptr;
    SDL_Window* SecondWindow = nullptr;
    SDL_GLContext Context = nullptr;
    bool IsDetachedMode = false;
    bool Swap = false;
    bool OneScreen = false;
    LayoutChoice Choice;
    std::optional<std::string> BackgroundKey;
    std::optional<BackgroundMode> BackgroundModeOverride;
    std::optional<LayoutPreview> Preview;
    // goes up when the layout, the background override or the preview changes
    int Version = 0;
    mutable PlanKey PlanKeys[2];
    mutable SurfacePlan Plans[2];
    Fit FitTop = Fit::Aspect, FitBottom = Fit::Aspect;
    WindowPlace MainTogetherPlace, MainDetachedPlace, SecondPlace;
    // drawable pixels per window size unit, from the main window when it opens: 1 unless SDL sizes windows in points (CreateMain)
    float PixelsPerUnit = 1;
    // what each window's fullscreen is (a hidden run keeps track without applying it)
    Fullscreen MainFull = Fullscreen::Off;
    bool SecondFull = false;
    ScreenRects MainRects, SecondRects;
    FrameView Shape;
    std::string Stats;
    // Whether swap interval is per window or per context; if per context it is set before each swap.
    bool IntervalPerContext = true;
    int CurrentInterval = -1;
};

}
