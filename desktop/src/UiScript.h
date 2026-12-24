// The --ui-script steps are in desktop/README.md.
#pragma once

#include <string>
#include <vector>

#include "MotionSample.h"

namespace Frontend
{

struct UiStep
{
    enum class Kind { Action, HoldConfirm, Text, Key, Pad, PadDown, PadUp, KeyDown, KeyUp, KeyRepeat, MouseDown, MouseUp, MouseMove, Wheel, Axis, Motion, Wait, Sleep, Frame, Shot, Screenshot, WaitScan, WaitSync, Quit } Type;
    std::string Arg;  // the action's name, the text, the key's or button's name, the file
    std::string Text; // the line as written
    unsigned Number = 0;
    int Value = 0;    // axis
    MotionSample Motion;
    int Line = 0;
};

// false (with the line's error on stderr) when a line isn't a step
bool LoadUiScript(const std::string& path, std::vector<UiStep>& steps);

}
