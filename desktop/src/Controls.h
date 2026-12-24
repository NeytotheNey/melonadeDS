// Fixed menu controls; in game, Input.h decides the mapping.
#pragma once

#include <SDL.h>

#include "types.h"

namespace Frontend
{

// what a key or a button does in the menus: Clear is X, Extra Y, Details Select, and a held confirm is HoldPress's (ui/Terminal.h)
enum class MenuAction { None, Up, Down, Left, Right, Confirm, Back, TabPrev, TabNext, Menu, Clear, Extra, Details };

// a controller button in the menus (Nintendo's face layout); Menu (Start, Guide) goes back to the game
MenuAction MenuButtonAction(int button);
// Keys the frontend handles itself; arrows, Enter and Space go to the menus' own navigation.
MenuAction MenuKeyAction(SDL_Keycode key);
// a letter that stands for a controller's button: Y, I and M, and X where [takesX]; none with Ctrl, Alt or the logo key in [modifiers]
MenuAction MenuLetterAction(SDL_Keycode key, Uint16 modifiers, bool takesX);

// the left stick's dead zone, for the focus it moves in the menus
constexpr int kStickDeadZone = 16000;

}
