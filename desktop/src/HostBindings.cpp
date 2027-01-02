#include "HostBindings.h"

#include <algorithm>
#include <cstdio>
#include <future>
#include <utility>
#include <vector>

#include "GPU3D_Vulkan.h"
#include "GbaCore.h"
#include "MelonInstance.h"
#ifdef VKRENDERER_ENABLED
#include "VulkanShared.h"
#endif

#include "achievements/Achievements.h"
#include "achievements/BadgeCache.h"
#include "DesktopEventMessenger.h"
#include "EmulatorThread.h"
#include "FileDialog.h"
#include "FileUtil.h"
#include "Gamescope.h"
#include "GameSession.h"
#include "Library.h"
#include "MetadataSync.h"
#include "Presenter.h"
#include "RewindStates.h"
#include "RomFile.h"
#include "RunConfig.h"
#include "SaveBindings.h"
#include "ScreenWindows.h"
#include "Secret.h"
#include "Settings.h"
#include "layout/Layouts.h"
#include "lua/LuaSession.h"
#include "render/Backgrounds.h"
#include "ui/Host.h"
#include "ui/Screens.h"
#include "ui/Ui.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

bool IsVulkanSupported()
{
#ifdef VKRENDERER_ENABLED
    return melonDS::VulkanRenderer::IsSupported();
#else
    return false;
#endif
}

// On the UI thread, as it asks the current GL context, whose driver is the emulator thread's too.
bool CanOpenGLShareWithVulkan()
{
#ifdef VKRENDERER_ENABLED
    const char* missing = melonDS::VulkanSharing::MissingGLExtension();
    if (missing)
        printf("Vulkan: can't be used: OpenGL has no %s\n", missing);
    return !missing;
#else
    return false;
#endif
}

// A GBA game's own screen as the core last drew it, wherever EXPAND's camera is; emulator thread.
Ui::GamePicture GbaPicture(MelonDSAndroid::GbaCore& core, bool withDrawings)
{
    using MelonDSAndroid::GbaCore;
    std::vector<u32> screen((size_t)GbaCore::SCREEN_WIDTH * GbaCore::SCREEN_HEIGHT);
    core.copyScreen(screen.data(), withDrawings);
    Ui::GamePicture picture {.Rgba = std::vector<u8>(screen.size() * 4), .Width = GbaCore::SCREEN_WIDTH, .Height = GbaCore::SCREEN_HEIGHT};
    for (size_t i = 0; i < screen.size(); i++)
    {
        // BGRA, whose alpha isn't opacity
        u32 pixel = screen[i];
        picture.Rgba[i * 4] = (u8)(pixel >> 16);
        picture.Rgba[i * 4 + 1] = (u8)(pixel >> 8);
        picture.Rgba[i * 4 + 2] = (u8)pixel;
        picture.Rgba[i * 4 + 3] = 255;
    }
    return picture;
}

}

void BindHost(Ui::Host& host, Ui::App& ui, GameSession& session, Options& opts, Settings& settings, Library& library, MetadataSync& metadata,
    LuaSession& luaSession, Achievements& achievements, BadgeCache& badges, Layouts& layouts, Backgrounds& backgrounds, ScreenWindows& windows,
    Presenter& presenter, AudioOutput& audio, EmulatorThread& emuThread, const std::shared_ptr<DesktopEventMessenger>& messenger,
    const fs::path& profileDir, SDL_Window* const& window, bool& running, bool& redraw, TitleStats& titleStats, std::string& raKeySource,
    bool& menuBooting, std::function<void()> applyFramePacing, std::function<AudioOutput::Config()> audioConfig,
    std::function<void()> applyRendererConfig)
{
    host.Settings = &settings;
    host.Library = &library;
    host.Metadata = &metadata;
    host.MayAskForCovers = !opts.Hidden && !opts.NoSync;
    host.Lua = &luaSession;
    host.Achievements = &achievements;
    host.Badges = achievements.IsEnabled() ? &badges : nullptr;
    host.HardcoreSession = [&] { return session.Emu != nullptr && session.HardcoreNow(); };
    host.PlayingWithOthers = [&] { return session.IsPlayingWithOthers(); };
    host.HardcoreAtNextStart = [&] { return achievements.WouldStartHardcore(settings.GetBool("ra_hardcore_enabled", false)); };
    // the player stopping the game or quitting: asked first while an unlock or a score hasn't reached RetroAchievements yet
    auto confirmStop = [&](std::function<void()> leave)
    {
        // the save last, as the game may go on until then
        auto stop = [&, leave = std::move(leave)] { LeaveGame(ui, session, leave); };
        if (!session.Emu || !achievements.HasPendingUnlocks())
        {
            stop();
            return;
        }
        if (!ui.HasScreen("ra/pending"))
            ui.Push(Ui::MakePendingUnlocksQuestion(stop));
    };
    host.RaKeySource = [&] { return raKeySource; };
    host.SaveRaKey = [&](const std::string& key) -> bool
    {
        bool kept = true;
        std::string stored = Frontend::ProtectSecret(profileDir, "desktop_ra_web_api_key", key);
        if (stored.empty())
        {
            ui.Toast("The key couldn't be stored safely; it's used for this run only");
            raKeySource = "command line";
            kept = false;
        }
        else
        {
            // stored, not an override: a key typed in the menus is kept even when --ra-web-api-key gave the run's
            settings.SetStored("desktop_ra_web_api_key", picojson::value(stored));
            settings.Save();
            raKeySource = "saved";
        }
        printf("settings: desktop_ra_web_api_key = (encrypted)\n");
        fflush(stdout);
        metadata.SetApiKey(key);
        return kept;
    };
    host.RemoveRaKey = [&]
    {
        Frontend::ForgetSecret(profileDir, "desktop_ra_web_api_key");
        settings.SetStored("desktop_ra_web_api_key", picojson::value(std::string()));
        settings.Save();
        raKeySource.clear();
        printf("settings: desktop_ra_web_api_key removed\n");
        fflush(stdout);
        metadata.SetApiKey("");
    };
    host.Hidden = opts.Hidden;
    host.GameRunning = [&] { return session.Emu != nullptr; };
    host.GameTitle = [&] { return Frontend::PathToUtf8(Frontend::PathFromUtf8(session.RomPath).stem()); };
    // Vulkan's part off the UI thread, as it loads the driver
    host.IsVulkanSupported = [check = std::shared_future<bool>()]() mutable -> std::optional<bool>
    {
        if (!check.valid())
            check = std::async(std::launch::async, [canShare = CanOpenGLShareWithVulkan()] { return canShare && IsVulkanSupported(); }).share();
        if (check.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return std::nullopt;
        return check.get();
    };
    host.IsGba = [&] { return session.Emu && !session.Ds; };
    host.RendererStatus = [&]
    {
        if (host.IsGba())
            return std::string(GBA_CORE_NAME);
        std::lock_guard guard(titleStats.Lock);
        if (titleStats.Renderer == RendererType::Software)
            return std::string("Software");
        return std::string(RendererName(titleStats.Renderer)) + " " + std::to_string(titleStats.Scale) + "x";
    };
    host.Reset = [&]
    {
        if (session.Emu)
            emuThread.PostAfterSave([&, ds = session.Ds](MelonDSAndroid::EmulatorCore& instance)
            {
                instance.reset();
                if (ds)
                    SetDateTime(opts, *ds->getNds());
                printf("reset\n");
                // (the reset reset the achievements' progress too: the list shows it)
                messenger->Post([&] { ui.AchievementsChanged(); });
            });
    };
    host.CaptureGame = [&](std::function<void(Ui::GamePicture)> done)
    {
        if (session.Gba)
        {
            emuThread.Post([&, gba = session.Gba, done = std::move(done)](MelonDSAndroid::EmulatorCore&)
            {
                messenger->Post([done, picture = GbaPicture(*gba, true)] { done(picture); });
            });
            return;
        }
        // not at once: a pass that's drawing holds a frame, which taking another could give back to the emulator
        messenger->Post([&, done = std::move(done)]
        {
            constexpr int MAX_SCALE = 4;
            Ui::GamePicture picture;
            Frame* frame = session.Emu ? AcquireFrame(*session.Emu, std::nullopt) : nullptr;
            if (frame)
            {
                PrepareFrame(frame);
                if (!presenter.ReadScreens(Frontend::FrameView::Of(*frame), MAX_SCALE, picture.Rgba, picture.Width, picture.Height, true))
                    picture = {};
                ReleaseFrame(frame);
            }
            if (picture.Rgba.empty())
                fprintf(stderr, "ui: no picture of the game\n");
            done(std::move(picture));
        });
    };
    host.ListSlots = [&] { return session.Slots.List(); };
    host.SlotFileNames = [&] { return session.Slots.FileNames(); };
    host.SaveSlot = [&](int slot, std::function<void(bool)> done)
    {
        if (!session.Emu)
        {
            done(false);
            return;
        }
        fs::path file = session.Slots.StatePath(slot);
        // Saves the state between frames, then the slot screenshot from the newest pushed frame.
        bool hasDrawings = LuaDrawingsInStatePictures(settings);
        emuThread.Post([&, slot, file, done, hasDrawings, gba = session.Gba](MelonDSAndroid::EmulatorCore& core)
        {
            bool ok = session.SaveState(core, file);
            Ui::GamePicture gbaPicture = ok && gba ? GbaPicture(*gba, hasDrawings) : Ui::GamePicture();
            messenger->Post([&, slot, ok, done, hasDrawings, gbaPicture = std::move(gbaPicture)]
            {
                if (ok && session.Emu)
                {
                    // the old picture goes first, as the app deletes it before it takes the new one
                    session.Slots.DeleteScreenshot(slot);
                    bool written = false;
                    if (!gbaPicture.Rgba.empty())
                        written = session.Slots.WriteOneScreenshot(slot, gbaPicture.Rgba, gbaPicture.Width, gbaPicture.Height);
                    else if (Frame* frame = AcquireFrame(*session.Emu, std::nullopt))
                    {
                        PrepareFrame(frame);
                        std::vector<u8> pixels;
                        int w = 0, h = 0;
                        Frontend::FrameView view = Frontend::FrameView::Of(*frame);
                        bool read = presenter.ReadFrame(view, pixels, w, h, hasDrawings);
                        ReleaseFrame(frame);
                        written = read && session.Slots.WriteScreenshot(slot, pixels, w, h, view.TopWidth, view.TopMargin, view.NativeLeft(), view.NativeTop());
                    }
                    if (written)
                        printf("slot %d screenshot: %s\n", slot, Frontend::PathToUtf8(session.Slots.ScreenshotPath(slot)).c_str());
                    else
                        fprintf(stderr, "slot %d: no screenshot\n", slot);
                }
                ui.SlotsChanged();
                done(ok);
            });
        });
    };
    host.LoadSlot = [&](int slot, std::function<void(bool)> done)
    {
        if (!session.Emu)
        {
            done(false);
            return;
        }
        // the menus and the hotkey don't offer it in hardcore; this is the last stop
        if (session.HardcoreNow())
        {
            fprintf(stderr, "ra: loading a state is off in hardcore mode\n");
            done(false);
            return;
        }
        if (session.IsPlayingWithOthers())
        {
            fprintf(stderr, "multiplayer: loading a state is off\n");
            done(false);
            return;
        }
        fs::path file = session.Slots.StatePath(slot);
        emuThread.PostAfterSave([&, file, done](MelonDSAndroid::EmulatorCore& core)
        {
            bool ok = session.LoadState(core, Frontend::PathToUtf8(file));
            // (the state brought its achievements' progress: the list shows it)
            messenger->Post([&, done, ok]
            {
                ui.AchievementsChanged();
                done(ok);
            });
        });
    };
    host.ListRewind = [&](std::function<void(Ui::RewindList)> done)
    {
        if (!session.Emu)
        {
            done({});
            return;
        }
        emuThread.PostAfterSave([&, done = std::move(done)](MelonDSAndroid::EmulatorCore& core)
        {
            messenger->Post([done, list = ListRewindStates(core)]() mutable { done(std::move(list)); });
        });
    };
    host.LoadRewind = [&](int frame, std::function<void(bool)> done)
    {
        // the menus and the hotkey don't offer it in hardcore; this is the last stop
        if (!session.Emu || session.HardcoreNow() || session.IsPlayingWithOthers())
        {
            fprintf(stderr, "rewind: not without a game, in hardcore mode or in multiplayer\n");
            done(false);
            return;
        }
        emuThread.PostAfterSave([&, frame, done = std::move(done)](MelonDSAndroid::EmulatorCore& core)
        {
            bool ok = session.LoadRewind(core, frame);
            // (the state brought its achievements' progress: the list shows it)
            messenger->Post([&, done, ok]
            {
                ui.AchievementsChanged();
                done(ok);
            });
        });
    };
    host.QuitToStart = [&, confirmStop]
    {
        confirmStop([&]
        {
            messenger->Post([&]
            {
                session.Stop();
                ui.ShowStart();
            });
        });
    };
    host.Quit = [&, confirmStop] { confirmStop([&] { running = false; }); };
    // Menu game start: [file] is the ROM to load, or empty with [error] when unpacking failed.
    auto bootFromMenus = [&](const std::string& path, const std::string& file, const std::string& error)
    {
        menuBooting = false;
        // the last boot's, which Boot doesn't clear without a file
        session.BootError.clear();
        bool hasStarted = !file.empty() && session.Boot(path, false, file);
        ui.LaunchBooted(hasStarted);
        if (hasStarted)
        {
            ui.CloseAll();
            // its GBA slot stayed empty
            if (!session.BootError.empty())
                ui.Toast(session.BootError);
        }
        else
        {
            if (ui.TopId() == Ui::UNPACKING_ID)
                ui.Pop();
            if (!error.empty())
                fprintf(stderr, "can't open %s: %s\n", path.c_str(), error.c_str());
            // back to the library (the game that ran before is stopped)
            if (!session.Emu && ui.TopId() != "library")
                ui.ShowStart();
            ui.Toast(!session.BootError.empty() ? session.BootError
                                                : "Couldn't open " + Frontend::PathToUtf8(Frontend::PathFromUtf8(path).filename()));
        }
    };
    // the start that counts: a cancelled one's file may still come
    auto bootTurn = std::make_shared<unsigned>(0);
    auto cancelBoot = [&, bootTurn]
    {
        ++*bootTurn;
        menuBooting = false;
        library.CancelPrepares();
        if (ui.TopId() == Ui::UNPACKING_ID)
            ui.Pop();
    };
    host.IsBooting = [&] { return menuBooting; };
    host.BootRom = [&, bootFromMenus, bootTurn, cancelBoot](const std::string& path) -> bool
    {
        if (menuBooting)
        {
            ui.Toast("Another game is starting");
            return false;
        }
        // before an archive is unpacked; Boot looks again
        if (std::string clash = session.SaveClashOf(path, false); !clash.empty())
        {
            fprintf(stderr, "can't start %s: %s\n", path.c_str(), clash.c_str());
            ui.Toast(clash);
            return false;
        }
        menuBooting = true;
        // a zip or 7z unpacked on the library's worker first, so the menus keep drawing
        if (Frontend::IsArchiveName(Frontend::PathFromUtf8(path)))
        {
            // over the menus until then, as the boot closes whatever is open
            if (ui.IsOpen())
                ui.Push(Ui::MakeUnpackingScreen(Frontend::PathToUtf8(Frontend::PathFromUtf8(path).filename()), cancelBoot));
            library.Prepare(path, [&ui, path, bootFromMenus, bootTurn, turn = ++*bootTurn](const std::string& file, const std::string& error)
            {
                if (turn != *bootTurn)
                    return;
                // the box's place is the card's now
                if (!file.empty())
                    ui.StartLaunch(path);
                bootFromMenus(path, file, error);
            });
        }
        else
        {
            ui.StartLaunch(path);
            messenger->Post([&, path, bootFromMenus] { bootFromMenus(path, path, ""); });
        }
        return true;
    };
    // the system's file dialog, or the app's browser where that can't be seen or opened; [picked] isn't called when it's cancelled
    auto pickPath = [&](Frontend::PickKind kind, const std::string& start, std::function<void(const std::string& path)> picked)
    {
        if (opts.Hidden)
            return;
        if (!Frontend::IsUnderGamescope())
        {
            std::optional<std::string> path;
            bool hasOpened = Frontend::ShowPickDialog(window, start, kind, path);
            if (path)
                picked(*path);
            if (hasOpened)
                return;
        }
        const Frontend::PickText& text = Frontend::PickTextFor(kind);
        ui.Push(Ui::MakeFileBrowserScreen(text.Title, text.Extensions, start, std::move(picked)));
    };
    host.OpenRom = [&, pickPath]
    {
        messenger->Post([&, pickPath]
        {
            std::vector<std::string> recent = RecentRoms(settings);
            std::string start = recent.empty() ? "" : Frontend::PathToUtf8(Frontend::PathFromUtf8(recent[0]).parent_path());
            auto boot = [&](const std::string& path) { (void)host.BootRom(path); };
            // a hidden run picks in the app's own browser, as no system dialog can be seen
            if (opts.Hidden)
            {
                const Frontend::PickText& text = Frontend::PickTextFor(Frontend::PickKind::Rom);
                ui.Push(Ui::MakeFileBrowserScreen(text.Title, text.Extensions, start, boot));
                return;
            }
            pickPath(Frontend::PickKind::Rom, start, boot);
        });
    };
    host.Layouts = &layouts;
    host.Backgrounds = &backgrounds;
    host.LayoutInUse = [&] { return windows.GetLayout().Id(); };
    host.LayoutSource = [&]() -> std::string
    {
        // where a pick goes, which a script's layout doesn't change
        using LayoutFrom = Frontend::GameSession::LayoutFrom;
        LayoutFrom from;
        session.ResolveLayout(&from, false);
        return from == LayoutFrom::Run ? "run" : from == LayoutFrom::Game ? "game" : "global";
    };
    host.PickLayoutInGame = [&](const std::string& id) { session.PickLayout(id); };
    host.GameKeyMapping = [&]() -> std::optional<std::string>
    {
        if (!session.Emu || session.IsFirmware)
            return std::nullopt;
        return session.KeyMapping();
    };
    host.PickGameKeyMapping = [&](const std::string& id) { return session.PickKeyMapping(id); };
    host.IsKeyMappingOfRun = [&] { return session.RunKeyMapping.has_value(); };
    // the layout editor's window: together the main one; detached the one asked for, or the focused one
    host.LayoutEditTarget = [&](int surface)
    {
        Frontend::LayoutEditTarget target;
        target.Detached = windows.IsDetached();
        target.Surface = !target.Detached ? 0 : surface < 0 ? windows.FocusedSurface() : std::clamp(surface, 0, 1);
        // the main window shows the top screen unless they're swapped
        target.TopScreen = (target.Surface == 0) != windows.IsSwapped();
        windows.SurfaceSize(target.Surface, target.W, target.H);
        return target;
    };
    host.SetLayoutPreview = [&](const std::optional<Frontend::LayoutPreview>& preview)
    {
        windows.SetPreview(preview);
        redraw = true;
    };
    host.ShownAsLayout = [&](int surface) { return windows.ShownAsLayout(surface); };
    host.LayoutsChanged = [&]
    {
        // layouts.json changed and the list was made again: the run's layout found again by its id (gone: the next one in line)
        session.Picks.RunLayout = session.Picks.RunLayoutId.empty() ? nullptr : layouts.Find(session.Picks.RunLayoutId);
        session.ApplyLayout();
    };
    host.PickBackgroundFile = [&, pickPath](std::function<void(const std::string&)> picked)
    {
        // after the frame, as Open ROM: the dialog is modal and the menus can't draw meanwhile
        messenger->Post([pickPath, picked] { pickPath(Frontend::PickKind::Image, "", picked); });
    };
    host.IsDetached = [&] { return windows.IsDetached(); };
    host.SetDetached = [&](bool detached)
    {
        windows.SetDetached(detached);
        session.RefreshTouchRect();
    };
    host.IsFullscreen = [&] { return windows.IsFullscreen(); };
    host.ToggleFullscreen = [&]
    {
        windows.ToggleFullscreen(0);
        session.RefreshTouchRect();
    };
    host.IsSwapped = [&] { return windows.IsSwapped(); };
    host.ToggleSwap = [&]
    {
        luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
        windows.ToggleSwap();
        session.RefreshTouchRect();
    };
    host.DeleteSlot = [&](int slot) { return session.Slots.Delete(slot); };
    host.PickFolder = [pickPath](const std::string& start, std::function<void(const std::string&)> picked)
    {
        pickPath(Frontend::PickKind::Folder, start, std::move(picked));
    };
    host.PickGbaRom = [pickPath](const std::string& current, std::function<void(const std::string&)> picked)
    {
        // it opens in the ROM's folder
        std::string start = current.empty() ? "" : Frontend::PathToUtf8(Frontend::PathFromUtf8(current).parent_path());
        pickPath(Frontend::PickKind::GbaRom, start, std::move(picked));
    };
    host.PickCheatFile = [&, pickPath](bool isGba, std::function<void(const std::string&)> picked)
    {
        Frontend::PickKind kind = isGba ? Frontend::PickKind::GbaCheats : Frontend::PickKind::Cheats;
        // a hidden run takes the file from its profile, through the app's own browser
        if (opts.Hidden)
        {
            const Frontend::PickText& text = Frontend::PickTextFor(kind);
            ui.Push(Ui::MakeFileBrowserScreen(text.Title, text.Extensions, Frontend::PathToUtf8(profileDir), std::move(picked)));
            return;
        }
        messenger->Post([pickPath, kind, picked = std::move(picked)] { pickPath(kind, "", picked); });
    };
    // the renderer settings again, on the emulator thread when a game runs (MakeConfiguration reads them there)
    auto applyToggles = [&]
    {
        Options::RenderToggles toggles = ReadToggles(opts, settings);
        if (session.Ds)
            session.PostDs([&, toggles](MelonDSAndroid::MelonInstance& instance) { opts.Toggles = toggles; session.UpdateConfiguration(instance); });
        else
            opts.Toggles = toggles;
    };
    host.ChangeSetting = [&, applyToggles, applyRendererConfig, applyFramePacing, audioConfig](const std::string& key,
        const picojson::value& value) -> bool
    {
        printf("settings: %s = %s\n", key.c_str(), value.serialize().c_str());
        fflush(stdout);
        auto text = [&] { return value.is<std::string>() ? value.get<std::string>() : value.to_str(); };
        // the windows' own, which they store
        if (key == "desktop_screens")
        {
            windows.SetDetached(text() == "detached");
            session.RefreshTouchRect();
            return true;
        }
        if (key == "desktop_swap_screens")
        {
            if (value.evaluate_as_boolean() != windows.IsSwapped())
            {
                luaSession.OnPlayerChanged(Frontend::LuaUiSetting::SwapScreens);
                windows.ToggleSwap();
            }
            session.RefreshTouchRect();
            return true;
        }
        if (key == "input_layout_id")
        {
            // the player's pick of the global layout wins over a script's
            luaSession.OnPlayerPickedLayout();
            settings.Set(key, value);
            session.ApplyLayout();
            return true;
        }
        if (key == "desktop_fit_top" || key == "desktop_fit_bottom")
        {
            std::string fit = text();
            windows.SetFit(key == "desktop_fit_top", fit == "integer" ? Frontend::Fit::Integer : fit == "stretch" ? Frontend::Fit::Stretch
                                                                                                                 : Frontend::Fit::Aspect);
            session.RefreshTouchRect();
            return true;
        }
        settings.Set(key, value);
        if (key == "rom_search_dirs")
        {
            library.SetFolders(settings.GetStringList(key), settings.IsOverridden(key));
            library.Rescan();
            return true;
        }
        if (key == "download_covers")
        {
            metadata.SetCovers(settings.GetBool(key, false));
            return true;
        }
        if (key == "video_renderer")
        {
            std::string r = text();
            RendererType requested = RendererFromSetting(r);
            session.PostDs([&, requested](MelonDSAndroid::MelonInstance& instance)
            {
                session.Renderer = requested;
                session.UpdateConfiguration(instance);
            });
            // the toggles shown for it change (edge marking for software, seams for OpenGL)
            return true;
        }
        if (key == "video_internal_resolution")
        {
            int value = std::clamp(settings.GetInt(key, 4), 1, 16);
            session.PostDs([&, value](MelonDSAndroid::MelonInstance& instance) { session.Scale = value; session.UpdateConfiguration(instance); });
            return true;
        }
        if (key == "video_hires_capture" || key == "video_filter_2d" || key == "video_sharper_rotated_2d" || key == "video_edge_marking"
            || key == "video_precise_depth" || key == "video_gl_seams" || key == "frame_pacing_smooth_30fps")
        {
            applyToggles();
            return true;
        }
        if (key == "enable_rewind" || key == "rewind_period" || key == "rewind_window")
        {
            session.SetRewind(ReadRewindSettings(settings));
            return true;
        }
        if (key.starts_with("perf_overlay_"))
        {
            ui.Performance.ApplySettings(settings);
            return true;
        }
        if (key == "desktop_smooth_textures")
        {
            int filter = SetValue(opts.Sets, "TexUpscale", TexUpscaleFromSetting(settings));
            session.PostDs([filter](MelonDSAndroid::MelonInstance& instance) { instance.getNds()->GPU.TexUpscale = filter; });
            return true;
        }
        if (key == "video_filtering" || key == "video_deband" || key == "video_ds_screen_colors" || key == "video_gba_screen_colors" || key == "video_screen_shadow")
        {
            applyRendererConfig();
            return true;
        }
        if (key == "frame_pacing_vsync" || key == "frame_pacing_buffer")
        {
            opts.VSync = settings.GetBool("frame_pacing_vsync", true);
            opts.FrameBuffer = settings.GetBool("frame_pacing_buffer", true);
            applyFramePacing();
            return true;
        }
        if (key == "desktop_fullscreen_mode")
        {
            windows.ApplyFullscreenMode();
            session.RefreshTouchRect();
            return true;
        }
        if (key == "frame_pacing_lock_60hz")
        {
            windows.ApplyExclusiveMode();
            return true;
        }
        if (key == "desktop_theme" || key == "terminal_accent" || key == "terminal_effects" || key == "terminal_crests")
        {
            ui.ApplyTheme();
            return true;
        }
        if (key == "desktop_bottom_no_title" || key == "desktop_bottom_on_top")
        {
            windows.ApplySecondStyle();
            return true;
        }
        if (key == "sound_enabled" || key == "volume" || key == "audio_latency" || key == "mute_fast_forward_audio")
        {
            audio.Apply(audioConfig());
            return true;
        }
        if (key == "fast_forward_speed_multiplier")
        {
            opts.FastForwardSpeed = FastForwardSpeed(settings);
            session.UpdateFastForward();
            return true;
        }
        // the rest is read when it's used
        return true;
    };
}

}
