// The console's own settings in the menus: the BIOS, the console type, the JIT, its sound's quality, Adaptive 3D and the clock; and its firmware, started without a game.
#pragma once

struct Options;
namespace Ui { class App; struct Host; }

namespace Frontend
{

class DesktopEventMessenger;
class EmulatorThread;
class GameSession;
class Settings;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindSystem(Ui::Host& host, Ui::App& ui, GameSession& session, EmulatorThread& emuThread, DesktopEventMessenger& messenger, Options& opts,
    Settings& settings);

}
