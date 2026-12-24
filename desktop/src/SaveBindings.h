// The games' saves in the menus: the save backups, their restore and their settings.
#pragma once

namespace Ui { struct Host; }

namespace Frontend
{

class DesktopEventMessenger;
class GameSession;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindSaves(Ui::Host& host, GameSession& session, DesktopEventMessenger& messenger);

}
