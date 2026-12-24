// The console's own settings in the menus: the BIOS, the console type, the JIT, its sound's quality, Adaptive 3D and the clock.
#pragma once

struct Options;
namespace Ui { struct Host; }

namespace Frontend
{

class EmulatorThread;
class GameSession;
class Settings;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindSystem(Ui::Host& host, GameSession& session, EmulatorThread& emuThread, Options& opts, Settings& settings);

}
