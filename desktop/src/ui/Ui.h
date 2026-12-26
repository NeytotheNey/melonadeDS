// The menus: Dear ImGui drawn after the game frame; nothing draws while no screen is up; UI thread only.
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <SDL.h>

#include "imgui.h"
#include "Controls.h"
#include "DragScroll.h"
#include "FocusReturn.h"
#include "Host.h"
#include "LaunchCard.h"
#include "PerformanceOverlay.h"
#include "RaOverlay.h"
#include "Screen.h"
#include "Screens.h"
#include "ScreenStack.h"
#include "TerminalColors.h"
#include "TerminalMath.h"
#include "Theme.h"
#include "PlatformOGL.h"

struct ImGuiWindow;

namespace Ui
{

class App
{
public:
    // Sets up ImGui and the theme; [hidden] runs do not follow monitor DPI so window shots stay equal.
    bool Init(SDL_Window* window, SDL_GLContext context, Host& host, bool hidden);
    void Shutdown();

    // Offers an SDL event to the menus first; held inputs stay with the menus until released.
    bool ProcessEvent(const SDL_Event& event);
    // the menus' own input, for --ui-script: as the keyboard or controller would send it
    void Inject(Frontend::MenuAction action);
    // confirm pressed or let go, for a press that's held
    void InjectConfirm(bool down);
    void InjectText(const std::string& text);

    // a screen is open: the game is paused behind it and gets no input
    bool IsOpen() const { return !Stack.empty(); }
    // there's something to draw (a screen, a toast, the keyboard or a RetroAchievements popup), so the window is drawn every frame
    bool Active() const;
    // the open menus change on their own soon (a toast, a blink, held input, queued input, a focus or a save to come, a motion), so they draw each pass
    bool NeedsFrames() const;
    std::string TopId() const;
    // a screen called [id] is open, anywhere on the stack
    bool HasScreen(const char* id) const;

    // builds the frame's draw data (once per present, before it), and draws it into the main window (current, its drawable bound)
    void BuildFrame();
    void Render();

    // the screen stack
    void Push(std::unique_ptr<Screen> screen);
    void Pop();
    Screen* Top() const { return Stack.empty() ? nullptr : Stack.back().get(); }
    // every screen closed: back to the game
    void CloseAll();
    // the library alone (no game), the home screen; [open] as MakeLibraryScreen's
    void ShowStart(LibraryOpen open = LibraryOpen::None);
    // The valid --open names are in desktop/README-details.md; in a RetroAchievements hardcore session "pause/load" is the pause menu.
    bool OpenPath(const std::string& path);
    void OpenPause();

    void Toast(const std::string& text);
    // the newest ones that show at once
    static constexpr size_t MAX_TOASTS = 3;

    // The card of the game at [path] (UTF-8) covers its start with full effects; the menus take no input until LaunchBooted.
    void StartLaunch(const std::string& path);
    // the boot is over: the game runs, or the card goes
    void LaunchBooted(bool hasStarted);
    bool HasLaunch() const { return Launch != nullptr; }
    // Each pass: where the game shows its screens (none before it runs), and [isShown] once its first frame is drawn; false once the card is gone.
    bool UpdateLaunch(const std::vector<LaunchArea>& areas, bool isShown);
    // the card's part in the second window, drawn over the game
    void RenderSecondLaunch(int width, int height);

    // RetroAchievements hooks: events from DrainEvents, session end, and list changes outside events.
    void OnAchievementEvent(const Frontend::AchievementEvent& event) { Ra.OnEvent(*this, event); }
    void EndAchievementSession() { Ra.EndSession(*this); }
    void AchievementsChanged() { Ra.Changed(); }
    uint32_t AchievementChanges() const { return Ra.Changes(); }
    // an indicator is up: the menus' frame is built with each present (drawn over the game), without drawing every pass as Active() does
    bool HasIndicators() { return Ra.HasIndicators(*this); }
    // Opens [url] in the browser; a toast in exclusive fullscreen, printed only in hidden runs.
    void OpenUrl(const std::string& url);
    // the main window back from minimized and in front, for a question that can't wait
    void ShowWindow();

    // the look from desktop_theme and the terminal_* settings, again (after one changed)
    void ApplyTheme();
    const TerminalColors& Terminal() const { return Terminal_; }
    const TerminalStyle& Style() const { return Style_; }
    // the Terminal colors in the Material roles, for what still draws with those
    const Palette& Colors() const { return Colors_; }
    // the app's old Material colors, which the RetroAchievements popups keep
    const Palette& PopupColors() const { return Terminal_.Dark ? DarkPalette() : LightPalette(); }

    // The time in seconds the frame is drawn for; a hidden run's goes on 1/60 a frame, so its shots stay equal.
    double Now() const { return FrameTime; }
    // something being drawn moves: the menus draw the next pass too (Motion and LoopSeconds in Terminal.h call it)
    void KeepMoving() { IsMoving = true; }

    Host& GetHost() { return *HostPtr; }
    // [v] reference pixels (the layout is made for 1280 x 720) at the window's UI scale
    float Px(float v) const { return v * Scale; }
    float GetScale() const { return Scale; }
    // the device's pixels in one of the window's points (1 except with fractional scaling)
    float PixelsPerPoint() const { return FramebufferScale; }
    // the Terminal fonts: Jersey 10 through BigAt (Terminal.h), and JetBrains Mono
    ImFont* Jersey = nullptr;
    ImFont* Mono = nullptr;
    // Mono under the old names, for the screens that still use those
    ImFont* Regular = nullptr;
    ImFont* Medium = nullptr;
    ImFont* Icons = nullptr;
    // Roboto, for the RetroAchievements popups
    ImFont* PopupRegular = nullptr;
    ImFont* PopupMedium = nullptr;
    // the last menu input came from a controller (the hints show its buttons instead of keys)
    bool UsingPad() const { return LastInputPad; }

    // a save or load is running: the screens take no input until it's done
    bool Busy = false;

    // After a focusable item, takes the focus when the screen opens (or returns) and remembers it.
    void TrackFocus(bool isDefault);
    // the screen being drawn gives the focus to its default item again (from that item on, in this frame or the next), as when it opened
    void RefocusDefault();

    // the item HoldPress (Terminal.h) sees pressed; opening and closing screens drop it, and a screen that swaps its items in place can too
    ItemPress Press;
    // dragging scrolls every list; an item that's dragged itself cancels it when it's pressed
    DragScroll Drag;
    // a value picked in a list over the screen, for the row [item] it opened from (SelectorRow); -1 when there's none
    void OfferPick(ImGuiID item, int index) { PickItem = item; PickIndex = index; }
    int TakePick(ImGuiID item);

    PerformanceOverlay Performance;

    // The on-screen keyboard editing [target]; [masked] shows dots; Ctrl+V pastes.
    void OpenKeyboard(std::string* target, const std::string& title, size_t maxLength = 32, bool masked = false);
    bool KeyboardOpen() const { return KeyboardTarget != nullptr; }

    // A 32x32 banner icon as a nearest-filtered texture, cached per [key] until its data changes.
    GLuint IconTexture(long long key, const std::shared_ptr<const std::vector<unsigned char>>& rgba);
    // A downloaded image as a texture (max 512 px), read on a worker; 0 until ready; [stamp] forces a reread.
    GLuint ArtTexture(const std::string& file, uint64_t stamp, bool topScreen, int& width, int& height);
    // a screen's own texture, deleted once the frame being built is drawn
    void DropTexture(GLuint texture) { DroppedTextures.push_back(texture); }
    // a slot was written, by a menu or the hotkey: the pause menu lists the slots again
    void SlotsChanged() { SlotChangeCount++; }
    uint32_t SlotChanges() const { return SlotChangeCount; }
    // images asked for and not ready yet (what --ui-script's wait-sync also waits for)
    bool ArtPending();

private:
    void ApplyScale(int w, int h, float framebufferScale);
    void DrawToasts();
    // a screen in its full-window ImGui window; a covered one takes no input and no focus
    ImGuiWindow* DrawScreen(Screen& screen, bool isCovered);
    // the top screen's item, or the keyboard's first key, gets the focus that nothing has
    void TakeFocusBack();
    void SendAction(Frontend::MenuAction action);
    void DrawKeyboard();
    void KeyboardType(const char* utf8);
    void KeyboardBackspace();
    void Back();
    void Menu();
    // an action that goes to ImGui as a gamepad key (down now, up a frame later through the trickling input queue)
    void SendPadKey(ImGuiKey key);
    void FeedPadButton(const SDL_ControllerButtonEvent& event);
    void FeedAxis(const SDL_ControllerAxisEvent& event);
    void SwallowHeld();
    // the mouse's state in ImGui and its backend let go when the menus open, and its capture when they close
    void ResetMouse();
    void ReleaseMouse();
    // steady milliseconds, also in a hidden run, as the card follows the game's real start
    static double LaunchNow();
    std::unique_ptr<LaunchCard> Launch;
    bool IsLaunchRunning = false;
    // the screen whose Draw is running
    Screen* Drawing = nullptr;

    Host* HostPtr = nullptr;
    SDL_Window* Window = nullptr;
    bool Hidden = false;
    bool Initialized = false;
    TerminalStyle Style_;
    TerminalColors Terminal_ = MakeTerminalColors(true, TerminalAccent::Melon);
    Palette Colors_ = PaletteFrom(Terminal_);
    void ApplyColors();
    bool IsThemeDark = true;   // desktop_theme's answer, kept as asking the system can take seconds
    bool IsScreenDark = false; // the top screen's IsAlwaysDark
    double FrameTime = 0;
    bool IsMoving = false;
    FocusReturn Return;
    ImGuiID PickItem = 0;
    int PickIndex = -1;
    float Scale = 1;
    float FramebufferScale = 1;
    float DpiScale = 1;
    bool StyleDirty = true;
    std::vector<std::unique_ptr<Screen>> Stack;
    // screens closed during a frame are kept until it ends, since their Draw may still be running
    std::vector<std::unique_ptr<Screen>> Closed;
    bool LastInputPad = false;

    // what the menus see held, to keep it from the game after they close
    std::set<SDL_Keycode> HeldKeys;
    std::set<int> HeldButtons;
    // the controller button that is ImGui's confirm while it's held
    int ConfirmButton = SDL_CONTROLLER_BUTTON_INVALID;
    std::set<SDL_Keycode> SwallowKeys;
    std::set<int> SwallowButtons;
    bool SwallowStick = false;
    int StickX = 0, StickY = 0;

    struct ToastItem { std::string Text; std::chrono::steady_clock::time_point Until; };
    std::vector<ToastItem> Toasts;
    RaOverlay Ra;

    std::string* KeyboardTarget = nullptr;
    std::string KeyboardTitle;
    size_t KeyboardMax = 32;
    bool KeyboardShift = false;
    bool KeyboardFocus = false;

    uint32_t SlotChangeCount = 0;
    std::vector<GLuint> DroppedTextures;
    void DeleteDroppedTextures();
    struct IconTex { GLuint Id = 0; std::shared_ptr<const std::vector<unsigned char>> Data; };
    std::map<long long, IconTex> IconTextures;
    // the art: textures by file (with "#top" for a top screen), what the worker has to read and what it has read
    void UploadArt();
    void StopArtWorker();
    struct ArtTex { GLuint Id = 0; int W = 0, H = 0; bool Failed = false; bool Queued = false; uint64_t LastUsed = 0, FailedAt = 0, Stamp = 0; };
    std::map<std::string, ArtTex> ArtTextures;
    struct ArtDecoded { std::string Key; uint64_t Stamp = 0; std::vector<unsigned char> Rgba; int W = 0, H = 0; };
    struct ArtJob { std::string Key; uint64_t Stamp = 0; };
    std::mutex ArtLock;
    std::condition_variable ArtWake;
    std::deque<ArtJob> ArtQueue;
    std::vector<ArtDecoded> ArtDone;
    std::thread ArtWorker;
    bool ArtStopping = false;
    uint64_t FrameNumber = 0;
    bool KeyboardMasked = false;

    std::vector<unsigned char> FontData[5];
    // the system's CJK fonts merged into the text fonts (file mappings)
    std::vector<std::pair<void*, const void*>> MappedFonts;
#ifndef _WIN32
    // Linux: the same, as each mapping's start and size (munmap)
    std::vector<std::pair<void*, size_t>> MappedFiles;
#endif
};

// "\xee\x80\xb7" for an icon's codepoint, to draw with App::Icons
const char* IconText(ImWchar icon);

}
