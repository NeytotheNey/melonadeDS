// The X server gone before the app, as at a sign-out: Xlib then ends the process at once, so the game has to end first.
#pragma once

#include <functional>

namespace Frontend
{

// [onLost] runs once, on the thread that notices it, before Xlib ends the process; an empty one takes it back. Does nothing without X11.
void SetDisplayLostHandler(std::function<void()> onLost);

}
