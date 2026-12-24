// Which keys the player's bindings take from the fixed hotkeys (F2 to F8, F10, P, Ctrl + R); plain logic, tested alone.
#pragma once

#include <set>

#include "Input.h"

namespace Frontend
{

// Whether a binding of [keyboard] with [pressed] in it is complete with the [held] keys. With Ctrl held, a binding without it only
// counts if Ctrl alone is bound too, as a game's button: otherwise Ctrl + R stays the reset though R is bound.
bool IsKeyTaken(const DeviceProfile& keyboard, const std::set<InputPart>& held, const InputPart& pressed);

}
