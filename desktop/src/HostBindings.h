// The menus' view of the app (Ui::Host): its fields and callbacks, set from main()'s objects.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include <SDL.h>

#include "Audio.h"
#include "CommandLine.h"

namespace Ui { class App; struct Host; }

namespace Frontend
{

class Achievements;
class Backgrounds;
class BadgeCache;
class DesktopEventMessenger;
class EmulatorThread;
class GameSession;
class Input;
class Layouts;
class Library;
class LuaSession;
class MetadataSync;
class Presenter;
class ScreenWindows;
class Settings;
struct TitleStats;

// The callbacks of [host] keep every reference: each must stay alive until the last callback can run (main stops the UI before its locals go); the three functions are copied into the callbacks that call them.
void BindHost(Ui::Host& host, Ui::App& ui, GameSession& session, Options& opts, Settings& settings, Library& library, MetadataSync& metadata,
    LuaSession& luaSession, Achievements& achievements, BadgeCache& badges, Layouts& layouts, Backgrounds& backgrounds, ScreenWindows& windows,
    Input& input, Presenter& presenter, AudioOutput& audio, EmulatorThread& emuThread, const std::shared_ptr<DesktopEventMessenger>& messenger,
    const std::filesystem::path& profileDir, SDL_Window* const& window, bool& running, bool& redraw, TitleStats& titleStats,
    std::string& raKeySource, bool& menuBooting, std::function<void()> applyFramePacing, std::function<AudioOutput::Config()> audioConfig,
    std::function<void()> applyRendererConfig);

}
