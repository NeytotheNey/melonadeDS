// The games' saves in the menus: where they are, the save backups, their restore and their settings.
#pragma once

#include <functional>
#include <string>

namespace Ui { class App; struct Host; }

namespace Frontend
{

class DesktopEventMessenger;
class GameSession;
struct SaveAnswer;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindSaves(Ui::Host& host, Ui::App& ui, GameSession& session, DesktopEventMessenger& messenger);

// After a failed Boot of [path] (UTF-8): why, in a dialog that stays, or which save to use; [startAgain] boots it once more with the pick.
void ShowRefusedStart(Ui::App& ui, GameSession& session, const std::string& path, std::function<void(const SaveAnswer& answer)> startAgain);

}
