// Which of the open screens are in sight; the top one is the stack's last. Tested without ImGui.
#pragma once

#include <memory>
#include <vector>

#include "Screen.h"

namespace Ui
{

// the screen in sight under the top dialog, past other dialogs, which aren't; null when there's none
Screen* CoveredScreen(const std::vector<std::unique_ptr<Screen>>& stack);
// a screen that fills the window covers the game, also with dialogs over it
bool HidesGame(const std::vector<std::unique_ptr<Screen>>& stack);

}
