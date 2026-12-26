// The games' saves in the menus: the save backups, their restore and their settings, and the question about a save that can't be written.
#pragma once

#include <functional>

namespace Ui { class App; struct Host; }

namespace Frontend
{

class DesktopEventMessenger;
class GameSession;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindSaves(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger);
// Calls [leave], which ends the game, once its save is finished and written, the last one asked for while it waits; if it can't be written, a dialog offers another try or to leave all the same.
void LeaveGame(Ui::App& ui, GameSession& session, std::function<void()> leave);

}
