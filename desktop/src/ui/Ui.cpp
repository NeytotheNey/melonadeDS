#include "Ui.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>

#include <fontconfig/fontconfig.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "imgui_internal.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"

#include "Fonts.h"
#include "Icons.h"
#include "Input.h"
#include "Library.h"
#include "Resources.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsPages.h"
#include "Terminal.h"
#include "Widgets.h"
#include "achievements/Achievements.h"
#include "layout/Layouts.h"
#include "lua/LuaSession.h"

using Frontend::MenuAction;

namespace Ui
{

const char* IconText(ImWchar icon)
{
    // a few at a time, so one expression can use more than one
    static char buffers[8][5];
    static int next = 0;
    char* out = buffers[next];
    next = (next + 1) % 8;
    unsigned c = icon;
    if (c < 0x80) { out[0] = (char)c; out[1] = 0; }
    else if (c < 0x800) { out[0] = (char)(0xC0 | (c >> 6)); out[1] = (char)(0x80 | (c & 0x3F)); out[2] = 0; }
    else { out[0] = (char)(0xE0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 0x3F)); out[2] = (char)(0x80 | (c & 0x3F)); out[3] = 0; }
    return out;
}

bool App::Init(SDL_Window* window, SDL_GLContext context, Host& host, bool hidden)
{
    HostPtr = &host;
    Window = window;
    Hidden = hidden;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    // a TV: the focus is always shown, and Esc (which the frontend takes for Back anyway) never clears it
    io.ConfigNavCursorVisibleAlways = true;
    io.ConfigNavEscapeClearFocusItem = false;
    if (!ImGui_ImplSDL2_InitForOpenGL(window, context))
        return false;
    // the controllers' buttons come through Feed*() as the fixed layout (Controls.cpp) says, not the backend's Xbox layout
    ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual, nullptr, 0);
    // the backend is built for GLES 3, whose shaders a desktop context (GLProfile.h) runs too
    if (!ImGui_ImplOpenGL3_Init("#version 300 es"))
        return false;

    if (!LoadResource(IDR_FONT_REGULAR, FontData[0]) || !LoadResource(IDR_FONT_MEDIUM, FontData[1]) || !LoadResource(IDR_FONT_ICONS, FontData[2])
        || !LoadResource(IDR_FONT_JERSEY, FontData[3]) || !LoadResource(IDR_FONT_MONO, FontData[4]))
    {
        fprintf(stderr, "ui: the fonts aren't in the exe\n");
        return false;
    }
    // the fallbacks merge into the font added last
#ifdef _WIN32
    auto fallbacks = [&](bool isMedium, const char*, float scale = 1)
    {
        AddFallbacks({isMedium ? L"YuGothM.ttc" : L"YuGothR.ttc", L"msgothic.ttc", L"malgun.ttf", L"msyh.ttc"}, scale, MappedFonts);
    };
#else
    auto fallbacks = [&](bool isMedium, const char* label, float scale = 1)
    {
        AddFallbacks(isMedium ? FC_WEIGHT_MEDIUM : FC_WEIGHT_REGULAR, label, scale, MappedFiles);
    };
#endif
    PopupRegular = AddFont(FontData[0], "Roboto Regular");
    fallbacks(false, "regular");
    PopupMedium = AddFont(FontData[1], "Roboto Medium");
    fallbacks(true, "medium");
    Icons = AddFont(FontData[2], "Material Symbols Outlined");
    Jersey = AddFont(FontData[3], "Jersey 10");
    // the Greek, Cyrillic and Latin letters Jersey lacks, their capitals as tall as its own
    MergeFont(FontData[4], "JetBrains Mono (big)", 0.9f);
    // Jersey's capitals fill half its size, so a CJK font at the full size would tower over them
    fallbacks(true, "big", 0.85f);
    Mono = AddFont(FontData[4], "JetBrains Mono", true);
    fallbacks(false, "mono");
    Regular = Medium = Mono;
    if (!PopupRegular || !PopupMedium || !Icons || !Jersey || !Mono)
        return false;
    io.FontDefault = Mono;
    ApplyTheme();
    if (HostPtr->Settings)
        Performance.ApplySettings(*HostPtr->Settings);
    Initialized = true;
    return true;
}

void App::Shutdown()
{
    if (!Initialized)
        return;
    for (auto& [key, texture] : IconTextures)
        glDeleteTextures(1, &texture.Id);
    IconTextures.clear();
    StopArtWorker();
    Performance.Close();
    for (auto& [key, texture] : ArtTextures)
    {
        if (texture.Id)
            glDeleteTextures(1, &texture.Id);
    }
    ArtTextures.clear();
    Stack.clear();
    Closed.clear();
    DeleteDroppedTextures();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
#ifdef _WIN32
    for (auto& [mapping, view] : MappedFonts)
    {
        UnmapViewOfFile(view);
        CloseHandle(mapping);
    }
#else
    for (auto& [view, size] : MappedFiles)
        munmap(view, size);
    MappedFiles.clear();
#endif
    MappedFonts.clear();
    Initialized = false;
}

void App::ApplyTheme()
{
    const Frontend::Settings* settings = HostPtr->Settings;
    std::string theme = settings ? settings->GetString("desktop_theme", "system") : "system";
    Style_ = {};
    if (settings)
    {
        Style_.Accent = AccentFromSetting(settings->GetString("terminal_accent", "melon"));
        Style_.Effects = EffectsFromSetting(settings->GetString("terminal_effects", "full"));
        Style_.Crests = settings->GetBool("terminal_crests", true);
    }
    Style_.Manila = theme == "manila";
    IsThemeDark = IsDarkTheme(theme);
    ApplyColors();
}

void App::ApplyColors()
{
    Terminal_ = MakeTerminalColors(IsScreenDark || IsThemeDark, Style_.Accent, Style_.Manila);
    Colors_ = PaletteFrom(Terminal_);
    StyleDirty = true;
}

bool App::Active() const
{
    return !Stack.empty() || !Toasts.empty() || KeyboardTarget != nullptr || Ra.Animating() || (Launch && Launch->NeedsDraw(LaunchNow()));
}

bool App::NeedsFrames() const
{
    const int dead = Frontend::kStickDeadZone;
    const Screen* top = Top();
    return !Toasts.empty() || KeyboardTarget != nullptr || (Ra.Animating() && !HidesGame(Stack)) || Busy || IsMoving
        || (Launch && Launch->NeedsDraw(LaunchNow())) || !HeldKeys.empty() || !HeldButtons.empty()
        || std::abs(StickX) > dead || std::abs(StickY) > dead || ImGui::IsKeyDown(ImGuiKey_GamepadL2) || ImGui::IsKeyDown(ImGuiKey_GamepadR2)
        || ImGui::IsAnyItemActive() || ImGui::IsAnyMouseDown() || !GImGui->InputEventsQueue.empty()
        || (top && (top->WantFocus || top->RefocusFrames > 0 || top->IsWaiting()));
}

std::string App::TopId() const
{
    return Stack.empty() ? "" : Stack.back()->Id();
}

bool App::HasScreen(const char* id) const
{
    for (const std::unique_ptr<Screen>& screen : Stack)
    {
        if (strcmp(screen->Id(), id) == 0)
            return true;
    }
    return false;
}

void App::ApplyScale(int w, int h, float framebufferScale)
{
    if (!Hidden)
    {
        float dpi = 0;
        int display = SDL_GetWindowDisplayIndex(Window);
        DpiScale = (display >= 0 && SDL_GetDisplayDPI(display, &dpi, nullptr, nullptr) == 0 && dpi > 0) ? dpi / 96.f : 1.f;
    }
    // UI scale: 1280x720 base, scaled with the window, never below the monitor's scale or 3/4 in short windows.
    float s = std::min(w / 1280.f, h / 720.f);
    s = std::max(s, DpiScale * std::clamp(h / (720.f * DpiScale), 0.75f, 1.f));
    s = std::min(s, w / 440.f);
    s = std::max(s, 0.5f);
    // that's in pixels, and ImGui's sizes are in window points: a drawable bigger than its window (Wayland's own fractional
    // scaling, with SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=0 or SDL2 itself) has more than one pixel a point, and ImGui draws them bigger
    s /= framebufferScale;
    FramebufferScale = framebufferScale;
    s = std::round(s * 20.f) / 20.f;
    if (s != Scale || StyleDirty)
    {
        Scale = s;
        ApplyStyle(Colors_, s);
        StyleDirty = false;
    }
}

void App::BuildFrame()
{
    DeleteDroppedTextures();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    // the controller's input is fed in by Feed*(), whether or not the backend sees a pad
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    bool isDark = Top() && Top()->IsAlwaysDark();
    if (isDark != IsScreenDark)
    {
        IsScreenDark = isDark;
        ApplyColors();
    }
    int w = (int)(io.DisplaySize.x * io.DisplayFramebufferScale.x), h = (int)(io.DisplaySize.y * io.DisplayFramebufferScale.y);
    ApplyScale(std::max(w, 1), std::max(h, 1), std::max(io.DisplayFramebufferScale.x, 0.01f));
    FrameNumber++;
    UploadArt();
    ImGui::NewFrame();

    auto now = std::chrono::steady_clock::now();
    FrameTime = Hidden ? FrameTime + 1 / 60. : std::chrono::duration<double>(now.time_since_epoch()).count();
    IsMoving = false;
    DragState drag = Drag.Update({Now(), Scale, Style_.Effects != TerminalEffects::Off});
    if (drag.IsDragging)
        Press.Drop();
    if (Return.Update())
        TakeFocusBack();
    if (drag.IsFlicking || Return.IsPending())
        KeepMoving();
    Toasts.erase(std::remove_if(Toasts.begin(), Toasts.end(), [&](const ToastItem& t) { return t.Until <= now; }), Toasts.end());
    // RetroAchievements' popups and indicators with the game, under a screen's dimming; a screen that fills the window holds them back
    if (HidesGame(Stack))
        Ra.Hold();
    else
        Ra.Draw(*this, ImGui::GetBackgroundDrawList());

    if (Screen* top = Top())
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImDrawList* background = ImGui::GetBackgroundDrawList();
        ImVec2 end(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y);
        // a dialog's screen stays in sight under it; otherwise an overlay has the game's last frame, dimmed, and the rest the ground
        Screen* covered = CoveredScreen(Stack);
        ImGuiWindow* coveredWindow = nullptr;
        Screen* lowest = covered ? covered : top;
        if (!lowest->Overlay() || lowest->Dims())
            background->AddRectFilled(viewport->Pos, end, lowest->Overlay() ? WithAlpha(Colors_.Scrim, 0.6f) : Terminal_.Ground);
        if (covered)
            coveredWindow = DrawScreen(*covered, true);
        bool wantedFocus = top->WantFocus;
        DrawScreen(*top, false);
        // after the dialog's Begin, which puts a new window behind the ones there
        if (coveredWindow)
            ImGui::BringWindowToDisplayBack(coveredWindow);
        // the item to focus is gone (or there's no default): the default next frame, then nothing
        if (wantedFocus && top->WantFocus && Top() == top)
        {
            if (top->FocusId)
                top->FocusId = 0;
            else
                top->WantFocus = false;
        }
    }
    if (KeyboardOpen())
        DrawKeyboard();
    if (Launch)
        Launch->DrawMain(*this, ImGui::GetForegroundDrawList(), LaunchNow());
    DrawToasts();
    // last, as the letters drawn before it can move the ones it uses
    Performance.Build(*this);
    ImGui::Render();
    Closed.clear();
}

void App::TakeFocusBack()
{
    if (KeyboardOpen())
        KeyboardFocus = true;
    else if (Screen* top = Top())
        top->WantFocus = true;
}

ImGuiWindow* App::DrawScreen(Screen& screen, bool isCovered)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    if (screen.WantFocus && !isCovered && !KeyboardOpen())
        ImGui::SetNextWindowFocus();
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus
        | ImGuiWindowFlags_NoScrollWithMouse;
    // the keyboard, the dialog or a starting game's card over the screen takes its input
    if (KeyboardOpen() || isCovered || Launch)
        flags |= ImGuiWindowFlags_NoInputs;
    ImGui::Begin(screen.Id(), nullptr, flags);
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (!isCovered && screen.Dims() && CoveredScreen(Stack))
    {
        ImVec2 end(viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y);
        ImGui::GetWindowDrawList()->AddRectFilled(viewport->Pos, end, WithAlpha(Terminal_.Ground, 0.6f));
    }
    // a covered screen's items neither take nor remember the focus
    Drawing = isCovered ? nullptr : &screen;
    screen.Draw(*this);
    Drawing = nullptr;
    ImGui::End();
    return window;
}

void App::Render()
{
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void App::TrackFocus(bool isDefault)
{
    // the screen being drawn, which isn't the top one any more once it opened another during its Draw
    Screen* s = Drawing;
    if (!s || KeyboardOpen())
        return;
    ImGuiID id = ImGui::GetItemID();
    bool disabled = (GImGui->LastItemData.ItemFlags & ImGuiItemFlags_Disabled) != 0;
    if (s->WantFocus && !disabled && (s->FocusId ? id == s->FocusId : isDefault))
    {
        ImGuiContext& g = *GImGui;
        // as the window's first item too, or its appearing focuses its first one next frame; before SetFocusID, which makes a child the focused window
        ImGui::SetItemDefaultFocus();
        ImGui::SetFocusID(id, ImGui::GetCurrentWindow());
        g.NavCursorVisible = true;
        g.NavHighlightItemUnderNav = true;
        ImGui::ScrollToItem();
        s->WantFocus = false;
        s->RefocusId = id;
        s->RefocusFrames = 1;
    }
    else if (s->RefocusFrames > 0 && id == s->RefocusId)
    {
        // held a few frames more, against ImGui's own focus of a new window's first item
        s->RefocusFrames--;
        if (!ImGui::IsItemFocused() && !ImGui::IsAnyItemActive())
        {
            ImGui::SetFocusID(id, ImGui::GetCurrentWindow());
            GImGui->NavCursorVisible = true;
        }
    }
    // Skip default focus for disabled items and while a focus is wanted.
    if (!disabled && ImGui::IsItemFocused() && !s->WantFocus)
        s->FocusId = id;
}

int App::TakePick(ImGuiID item)
{
    if (PickIndex < 0 || PickItem != item)
        return -1;
    int index = PickIndex;
    PickIndex = -1;
    return index;
}

void App::RefocusDefault()
{
    if (!Drawing)
        return;
    Drawing->WantFocus = true;
    Drawing->FocusId = 0;
}

double App::LaunchNow()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void App::StartLaunch(const std::string& path)
{
    if (!HostPtr->HasLaunchCard || !IsMotionAllowed(MotionKind::Split, Style_.Effects))
        return;
    Frontend::LibraryEntry game;
    // a game that isn't in the library has its file's name
    game.FileName = Frontend::PathToUtf8(Frontend::PathFromUtf8(path).filename());
    if (HostPtr->Library)
    {
        std::shared_ptr<const std::vector<Frontend::LibraryEntry>> games = HostPtr->Library->Entries();
        auto found = std::find_if(games->begin(), games->end(), [&](const Frontend::LibraryEntry& entry) { return entry.Path == path; });
        if (found != games->end())
            game = *found;
    }
    Launch = std::make_unique<LaunchCard>(game, LaunchNow());
    IsLaunchRunning = false;
    Busy = true;
    printf("ui: launch card\n");
    fflush(stdout);
}

void App::LaunchBooted(bool hasStarted)
{
    if (!Launch)
        return;
    Busy = false;
    IsLaunchRunning = hasStarted;
    if (hasStarted)
        Launch->Timeline.SetRunning(LaunchNow());
    else
        Launch.reset();
}

bool App::UpdateLaunch(const std::vector<LaunchArea>& areas, bool isShown)
{
    if (!Launch)
        return false;
    double now = LaunchNow();
    if (isShown)
        Launch->Timeline.OnFirstFrame(now, areas);
    else
        Launch->Timeline.SetAreas(now, areas);
    if (Launch->Timeline.IsOver(now))
        Launch.reset();
    return Launch != nullptr;
}

void App::RenderSecondLaunch(int width, int height)
{
    if (Launch)
        Launch->DrawSecond(*this, width, height);
}

void App::Push(std::unique_ptr<Screen> screen)
{
    // a menu over the running game, whose first frame may then not come
    if (IsLaunchRunning)
        Launch.reset();
    if (Stack.empty())
    {
        // what the menus didn't see while they were closed
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputKeys();
        ResetMouse();
        SwallowKeys.clear();
        SwallowButtons.clear();
        SwallowStick = false;
    }
    Press.Drop();
    Drag.Cancel();
    screen->WantFocus = true;
    Stack.push_back(std::move(screen));
    printf("ui: %s\n", Stack.back()->Id());
    fflush(stdout);
}

void App::Pop()
{
    if (Stack.empty())
        return;
    Press.Drop();
    Drag.Cancel();
    Closed.push_back(std::move(Stack.back()));
    Stack.pop_back();
    if (Stack.empty())
    {
        KeyboardTarget = nullptr;
        SwallowHeld();
        ReleaseMouse();
        printf("ui: closed\n");
    }
    else
    {
        Stack.back()->WantFocus = true;
        printf("ui: %s\n", Stack.back()->Id());
    }
    fflush(stdout);
}

void App::CloseAll()
{
    if (Stack.empty())
        return;
    Press.Drop();
    Drag.Cancel();
    while (!Stack.empty())
    {
        Closed.push_back(std::move(Stack.back()));
        Stack.pop_back();
    }
    KeyboardTarget = nullptr;
    SwallowHeld();
    ReleaseMouse();
    printf("ui: closed\n");
    fflush(stdout);
}

void App::ReleaseMouse()
{
    // Release the mouse capture when menus close, or it would hold the mouse.
    SDL_CaptureMouse(SDL_FALSE);
}

void App::ResetMouse()
{
    // Release a button seen down but not up in the backend and ImGui, or it would capture or drag.
    if (ImGui::IsAnyMouseDown())
        printf("ui: a mouse button held since the menus closed let go\n");
    for (Uint8 button = SDL_BUTTON_LEFT; button <= SDL_BUTTON_X2; button++)
    {
        SDL_Event up {};
        up.type = SDL_MOUSEBUTTONUP;
        up.button.windowID = SDL_GetWindowID(Window);
        up.button.button = button;
        up.button.state = SDL_RELEASED;
        ImGui_ImplSDL2_ProcessEvent(&up);
    }
    ImGuiIO& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputMouse();
}

void App::ShowStart(LibraryOpen open)
{
    while (!Stack.empty())
    {
        Closed.push_back(std::move(Stack.back()));
        Stack.pop_back();
    }
    KeyboardTarget = nullptr;
    Push(MakeLibraryScreen(open));
}

void App::OpenPause()
{
    Push(MakePauseScreen());
}

bool App::OpenPath(const std::string& path)
{
    bool game = HostPtr->GameRunning && HostPtr->GameRunning();
    if (path == "start" || path == "library" || path == "library/details" || path == "library/settings" || path == "library/settings/mods")
    {
        // the home screen, which a running game would have to stop for
        if (game)
            return false;
        ShowStart(path == "library/details" ? LibraryOpen::Details : path == "library/settings" ? LibraryOpen::Settings
                  : path == "library/settings/mods" ? LibraryOpen::SettingsMods : LibraryOpen::None);
    }
    else if (path == "pause/mods" || path.rfind("pause/mods/options/", 0) == 0)
    {
        // the Mods panel, or a script's options over it by its id
        Frontend::LuaSession* lua = HostPtr->Lua;
        if (!game || !lua || !lua->HasScripts())
            return false;
        std::optional<Frontend::LuaScriptStatus> script;
        if (path != "pause/mods")
        {
            std::string id = path.substr(19);
            if (id.empty() || id.size() > 4 || id.find_first_not_of("0123456789") != std::string::npos)
                return false;
            script = lua->Script(std::stoi(id));
            if (!script || script->Options.empty())
                return false;
        }
        if (Stack.empty())
            OpenPause();
        Push(MakeModsScreen());
        if (script)
            Push(MakeLuaOptionsScreen(*script));
    }
    else if (path == "pause/cheats")
    {
        if (!game || !HostPtr->CheatRom || !HostPtr->CheatRom() || (HostPtr->HardcoreSession && HostPtr->HardcoreSession()))
            return false;
        if (Stack.empty())
            OpenPause();
        Push(MakeGameCheatsScreen(*HostPtr->CheatRom()));
    }
    else if (path == "cheats")
    {
        if (game && Stack.empty())
            OpenPause();
        Push(MakeSettingsScreen("cheats"));
        Push(MakeCheatGamesScreen());
    }
    else if (path == "pause/multiplayer")
    {
        if (!game || (HostPtr->IsGba && HostPtr->IsGba()) || (HostPtr->IsFirmware && HostPtr->IsFirmware()))
            return false;
        if (Stack.empty())
            OpenPause();
        Push(MakeMultiplayerScreen(*this));
    }
    else if (path == "pause/achievements")
    {
        // the session's achievement list, while it has a game with achievements
        if (!game || !HasAchievementList(*HostPtr))
            return false;
        if (Stack.empty())
            OpenPause();
        Push(MakeAchievementsScreen());
    }
    else if (path == "pause" || path == "pause/save" || path == "pause/load" || path == "pause/layout")
    {
        bool isGba = HostPtr->IsGba && HostPtr->IsGba();
        if (!game || (isGba && path == "pause/layout"))
            return false;
        // a RetroAchievements hardcore session loads no states: pause/load is the pause menu alone
        bool hardcore = HostPtr->HardcoreSession && HostPtr->HardcoreSession();
        bool canSave = !HostPtr->IsFirmware || !HostPtr->IsFirmware();
        if (canSave && (path == "pause/save" || (path == "pause/load" && !hardcore)))
            Push(MakeStatesScreen(path == "pause/save"));
        else if (Stack.empty())
            OpenPause();
        if (path == "pause/layout")
            Push(MakeLayoutsScreen(LayoutsFor::InGame));
    }
    else if (path == "layouts")
    {
        if (game && Stack.empty())
            OpenPause();
        Push(MakeSettingsScreen("display"));
        Push(MakeLayoutsScreen(LayoutsFor::Global));
    }
    else if (path == "layout-editor" || path.rfind("layout-editor/", 0) == 0)
    {
        // the layout in use, a new one ("new"), or a custom one by its id; over the pause menu with a game, over the layouts list without
        std::string rest = path.size() > 14 ? path.substr(14) : "";
        LayoutEditorOpen open;
        open.Kind = rest.empty() ? LayoutEditorOpen::What::InUse : rest == "new" ? LayoutEditorOpen::What::New : LayoutEditorOpen::What::Layout;
        open.Id = open.Kind == LayoutEditorOpen::What::Layout ? rest : "";
        if (open.Kind == LayoutEditorOpen::What::Layout && (!HostPtr->Layouts || !HostPtr->Layouts->FindCustom(open.Id)))
            return false;
        if (game && Stack.empty())
            OpenPause();
        else if (!game)
        {
            Push(MakeSettingsScreen("display"));
            Push(MakeLayoutsScreen(LayoutsFor::Global));
        }
        return OpenLayoutEditor(*this, open);
    }
    else if (path == "settings" || path.rfind("settings/", 0) == 0 || path == "input")
    {
        std::string tab = path.size() > 9 && path != "input" ? path.substr(9) : "";
        bool login = tab == "achievements/login";
        bool overlay = tab == "performance/overlay";
        bool firmware = tab == "emulation/firmware";
        if (login)
            tab = "achievements";
        else if (overlay)
            tab = "performance";
        else if (firmware)
            tab = "emulation";
        if (tab != "" && SettingsPageIndex(tab) < 0)
            return false;
        // the login only while there's a client to log in with
        if (login && !(HostPtr->Achievements && HostPtr->Achievements->IsEnabled()))
            return false;
        if (game && Stack.empty())
            OpenPause();
        Push(MakeSettingsScreen(path == "input" ? "controls" : tab));
        if (path == "input")
        {
            Push(MakeKeyProfilesScreen(KeyProfilesFor::Settings));
            Push(MakeInputScreen());
        }
        if (login)
            Push(MakeRaLoginScreen());
        if (overlay)
            Push(MakePerformanceOverlayScreen());
        if (firmware)
            Push(MakeFirmwareScreen());
    }
    else if (path == "keyboard")
        Push(MakeKeyboardTestScreen());
    else
        return false;
    return true;
}

void App::Toast(const std::string& text)
{
    // over 50 letters it stays long enough to be read
    int shownMs = std::max(2500, (int)text.size() * 50);
    Toasts.push_back({text, std::chrono::steady_clock::now() + std::chrono::milliseconds(shownMs)});
    if (Toasts.size() > MAX_TOASTS)
        Toasts.erase(Toasts.begin());
    printf("ui: toast \"%s\"\n", text.c_str());
    fflush(stdout);
}

void App::OpenUrl(const std::string& url)
{
    // (exclusive fullscreen is SDL_WINDOW_FULLSCREEN without the desktop bit; the browser coming up would take the display from it)
    Uint32 flags = SDL_GetWindowFlags(Window);
    if ((flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN)
    {
        Toast("Leave fullscreen to open the page");
        return;
    }
    printf("ui: open %s\n", url.c_str());
    fflush(stdout);
    if (Hidden)
        return;
#ifndef _WIN32
    if (SDL_OpenURL(url.c_str()) != 0)
        Toast("Couldn't open the page");
#else
    int size = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    if (size <= 0)
        return;
    std::wstring wide(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, wide.data(), size);
    // ShellExecuteW's result is a fake HINSTANCE: above 32 for success
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32)
        Toast("Couldn't open the page");
#endif
}

void App::ShowWindow()
{
    if (Hidden)
        return;
    if (SDL_GetWindowFlags(Window) & SDL_WINDOW_MINIMIZED)
        SDL_RestoreWindow(Window);
    SDL_RaiseWindow(Window);
}

void App::DrawToasts()
{
    if (Toasts.empty())
        return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    float y = viewport->Pos.y + viewport->Size.y - Px(88);
    for (auto it = Toasts.rbegin(); it != Toasts.rend(); ++it)
    {
        float size = FontPx(*this, Mono, MONO_14), line = LineWidth(*this);
        float padX = Px(18), wrap = std::max(viewport->Size.x - 2 * padX - Px(24), 1.f);
        ImVec2 t = Mono->CalcTextSizeA(size, FLT_MAX, wrap, it->Text.c_str());
        float h = Px(44) + std::max(t.y - size, 0.f);
        ImVec2 min = Snap(*this, ImVec2(viewport->Pos.x + (viewport->Size.x - t.x) / 2 - padX, y - h));
        ImVec2 max = Snap(*this, ImVec2(min.x + t.x + 2 * padX, y));
        FillAt(draw, min, max, Terminal_.SegmentLine);
        FillAt(draw, ImVec2(min.x + line, min.y + line), ImVec2(max.x - line, max.y - line), Terminal_.Ground);
        draw->AddText(Mono, size, ImVec2(IM_ROUND(min.x + padX), IM_ROUND(min.y + (h - t.y) / 2)), Terminal_.Ink, it->Text.c_str(),
            nullptr, wrap);
        y -= h + Px(8);
    }
}

void App::SwallowHeld()
{
    SwallowKeys = HeldKeys;
    SwallowButtons = HeldButtons;
    SwallowStick = std::abs(StickX) > Frontend::kStickDeadZone || std::abs(StickY) > Frontend::kStickDeadZone;
}

void App::Back()
{
    if (Busy)
        return;
    if (KeyboardOpen())
    {
        KeyboardTarget = nullptr;
        return;
    }
    Screen* top = Top();
    if (!top || top->Back(*this))
        return;
    Pop();
}

void App::Menu()
{
    // Start or Guide in the menus: back to the game, or with none the screen's own (the library's menu)
    if (Busy || KeyboardOpen())
        return;
    // A screen with its own cards gets the press when back on top; never pop past it and lose its changes.
    for (size_t i = Stack.size(); i-- > 0;)
    {
        if (!Stack[i]->OwnsMenuButton())
            continue;
        if (i + 1 == Stack.size())
        {
            Stack[i]->MenuButton(*this);
            return;
        }
        while (Stack.size() > i + 1)
            Pop();
        return;
    }
    if (HostPtr->GameRunning && HostPtr->GameRunning())
        CloseAll();
    else if (Screen* top = Top())
        top->MenuButton(*this);
}

void App::SendPadKey(ImGuiKey key)
{
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(key, true);
    io.AddKeyEvent(key, false);
}

void App::SendAction(MenuAction action)
{
    if (action == MenuAction::Back)
        Back();
    else if (action == MenuAction::Menu)
        Menu();
    if (!Top() || KeyboardOpen())
        return;
    switch (action)
    {
    case MenuAction::TabPrev: Top()->Tab(*this, -1); break;
    case MenuAction::TabNext: Top()->Tab(*this, 1); break;
    case MenuAction::Clear: Top()->Clear(*this); break;
    case MenuAction::Extra: Top()->Extra(*this); break;
    case MenuAction::Details: Top()->Details(*this); break;
    default: break;
    }
}

void App::Inject(MenuAction action)
{
    LastInputPad = true;
    if (!IsOpen() && !KeyboardOpen())
    {
        if (action == MenuAction::Menu && HostPtr->GameRunning && HostPtr->GameRunning())
            OpenPause();
        return;
    }
    if (Busy && action != MenuAction::Menu)
        return;
    switch (action)
    {
    case MenuAction::Up: SendPadKey(ImGuiKey_GamepadDpadUp); break;
    case MenuAction::Down: SendPadKey(ImGuiKey_GamepadDpadDown); break;
    case MenuAction::Left: SendPadKey(ImGuiKey_GamepadDpadLeft); break;
    case MenuAction::Right: SendPadKey(ImGuiKey_GamepadDpadRight); break;
    case MenuAction::Confirm: SendPadKey(ImGuiKey_GamepadFaceDown); break;
    default: SendAction(action); break;
    }
}

void App::InjectConfirm(bool down)
{
    LastInputPad = true;
    if (!down || ((IsOpen() || KeyboardOpen()) && !Busy))
        ImGui::GetIO().AddKeyEvent(ImGuiKey_GamepadFaceDown, down);
}

void App::InjectText(const std::string& text)
{
    if (KeyboardOpen())
        KeyboardType(text.c_str());
    else
        fprintf(stderr, "ui: text \"%s\": no text field is being edited\n", text.c_str());
}

void App::FeedPadButton(const SDL_ControllerButtonEvent& event)
{
    bool down = event.type == SDL_CONTROLLERBUTTONDOWN;
    ImGuiIO& io = ImGui::GetIO();
    // A and B by the pad's face layout
    MenuAction action = HostPtr->Input ? HostPtr->Input->MenuButton(event.which, event.button) : Frontend::MenuButtonAction(event.button);
    // a press while busy is dropped; its release still goes through so nothing stays held
    if (Busy && down && action != MenuAction::None)
        return;
    switch (action)
    {
    case MenuAction::Up: io.AddKeyEvent(ImGuiKey_GamepadDpadUp, down); break;
    case MenuAction::Down: io.AddKeyEvent(ImGuiKey_GamepadDpadDown, down); break;
    case MenuAction::Left: io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, down); break;
    case MenuAction::Right: io.AddKeyEvent(ImGuiKey_GamepadDpadRight, down); break;
    // ImGui's "activate" is its south button; the fixed layout's A is the east one
    case MenuAction::Confirm:
        if (down)
        {
            ConfirmButton = event.button;
            io.AddKeyEvent(ImGuiKey_GamepadFaceDown, true);
        }
        break;
    default:
        if (down)
            SendAction(action);
        break;
    }
    // by the button, as confirm itself can change the pad's face layout
    if (!down && event.button == ConfirmButton)
    {
        ConfirmButton = SDL_CONTROLLER_BUTTON_INVALID;
        io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
    }
}

void App::FeedAxis(const SDL_ControllerAxisEvent& event)
{
    ImGuiIO& io = ImGui::GetIO();
    const int dead = Frontend::kStickDeadZone;
    float v = event.value / 32767.f;
    if (event.axis == SDL_CONTROLLER_AXIS_LEFTX)
    {
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, event.value < -dead, std::max(0.f, -v));
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, event.value > dead, std::max(0.f, v));
    }
    else if (event.axis == SDL_CONTROLLER_AXIS_LEFTY)
    {
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, event.value < -dead, std::max(0.f, -v));
        io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, event.value > dead, std::max(0.f, v));
    }
    // the triggers, which only the layout editor reads (its resize); ImGui's navigation leaves them alone
    else if (event.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT)
        io.AddKeyAnalogEvent(ImGuiKey_GamepadL2, event.value > dead, std::max(0.f, v));
    else if (event.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
        io.AddKeyAnalogEvent(ImGuiKey_GamepadR2, event.value > dead, std::max(0.f, v));
}

bool App::ProcessEvent(const SDL_Event& event)
{
    if (!Initialized)
        return false;
    Uint32 mainId = SDL_GetWindowID(Window);
    bool open = IsOpen() || KeyboardOpen();
    switch (event.type)
    {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    {
        SDL_Keycode key = event.key.keysym.sym;
        bool down = event.type == SDL_KEYDOWN;
        if (down)
            HeldKeys.insert(key);
        else
            HeldKeys.erase(key);
        if (!open)
        {
            if (SwallowKeys.count(key))
            {
                if (!down)
                    SwallowKeys.erase(key);
                return true;
            }
            // the game's (the pause menu is the input mapping's Pause, Esc by default)
            return false;
        }
        // the hotkeys keep working in the menus
        if (key >= SDLK_F1 && key <= SDLK_F12)
            return false;
        LastInputPad = false;
        SDL_Event copy = event;
        // as typed in the main window, from whichever window has the focus
        copy.key.windowID = mainId;
        // every release reaches ImGui, as what the key does can have changed since it was pressed; one it never saw pressed does nothing
        if (!down)
        {
            ImGui_ImplSDL2_ProcessEvent(&copy);
            return true;
        }
        if (KeyboardOpen())
        {
            if (key == SDLK_BACKSPACE)
                KeyboardBackspace();
            else if (key == SDLK_v && (event.key.keysym.mod & KMOD_CTRL))
            {
                // pasted (a key copied from the RetroAchievements site), one line of it
                if (char* clip = SDL_GetClipboardText())
                {
                    std::string text = clip;
                    SDL_free(clip);
                    text = text.substr(0, text.find_first_of("\r\n"));
                    KeyboardType(text.c_str());
                }
            }
            else if (!event.key.repeat && (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_ESCAPE))
                KeyboardTarget = nullptr;
            else if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_LEFT || key == SDLK_RIGHT)
                ImGui_ImplSDL2_ProcessEvent(&copy);
            return true;
        }
        MenuAction action = Frontend::MenuKeyAction(key);
        if (action == MenuAction::None)
            action = Frontend::MenuLetterAction(key, event.key.keysym.mod, Top() && Top()->TakesXKey());
        if (action != MenuAction::None)
        {
            // a held key repeats: only its first press counts, so holding Esc doesn't close one menu after another
            if (!event.key.repeat && !Busy)
            {
                if (Top() && key == SDLK_DELETE)
                    Top()->DeleteKey(*this);
                else
                    SendAction(action);
            }
            return true;
        }
        // ImGui repeats held keys itself; one held since before the menus opened would count as pressed again
        if (Busy || event.key.repeat)
            return true;
        // the rest (arrows, Enter, Space, Tab) is ImGui's keyboard navigation
        ImGui_ImplSDL2_ProcessEvent(&copy);
        return true;
    }
    case SDL_TEXTINPUT:
        if (KeyboardOpen())
        {
            KeyboardType(event.text.text);
            return true;
        }
        return open;
    case SDL_CONTROLLERBUTTONDOWN:
    case SDL_CONTROLLERBUTTONUP:
    {
        int button = event.cbutton.button;
        bool down = event.type == SDL_CONTROLLERBUTTONDOWN;
        if (down)
            HeldButtons.insert(button);
        else
            HeldButtons.erase(button);
        if (!open)
        {
            if (SwallowButtons.count(button))
            {
                if (!down)
                    SwallowButtons.erase(button);
                return true;
            }
            // the game's (the pause menu is the input mapping's Pause, Guide or Select + Start by default)
            return false;
        }
        LastInputPad = true;
        FeedPadButton(event.cbutton);
        return true;
    }
    case SDL_CONTROLLERAXISMOTION:
    {
        const int dead = Frontend::kStickDeadZone;
        if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)
            StickX = event.caxis.value;
        else if (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)
            StickY = event.caxis.value;
        if (!open)
        {
            if (SwallowStick)
            {
                if (std::abs(StickX) > dead || std::abs(StickY) > dead)
                    return true;
                // back in the middle: the game gets this one, which releases its D-pad
                SwallowStick = false;
            }
            return false;
        }
        if (std::abs(event.caxis.value) > dead)
            LastInputPad = true;
        FeedAxis(event.caxis);
        return true;
    }
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEWHEEL:
    {
        if (!open)
            return false;
        Uint32 windowId = event.type == SDL_MOUSEMOTION ? event.motion.windowID
                        : event.type == SDL_MOUSEWHEEL ? event.wheel.windowID : event.button.windowID;
        // the menus are only in the main window; the other one takes no touch while they're open, but a drag can end there
        if (windowId != mainId)
        {
            if (event.type == SDL_MOUSEBUTTONUP)
            {
                SDL_Event copy = event;
                copy.button.windowID = mainId;
                ImGui_ImplSDL2_ProcessEvent(&copy);
            }
            return true;
        }
        if (event.type == SDL_MOUSEBUTTONDOWN)
            LastInputPad = false;
        ImGui_ImplSDL2_ProcessEvent(&event);
        return true;
    }
    case SDL_WINDOWEVENT:
        ImGui_ImplSDL2_ProcessEvent(&event);
        return false;
    default:
        return false;
    }
}

}
