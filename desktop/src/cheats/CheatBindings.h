// Ties the cheat database to the running game and to the menus.
#pragma once

namespace Ui { class App; struct Host; }

namespace Frontend
{

class Cheats;
class GameSession;
class SessionCheats;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindCheats(Ui::Host& host, Ui::App& ui, Cheats& cheats, SessionCheats& sessionCheats, GameSession& session);

}
