// The controllers, the microphone and the widescreen default in the menus.
#pragma once

namespace Ui { struct Host; }

namespace Frontend
{

class Input;
class MicInput;
class Settings;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindInput(Ui::Host& host, Input& input, MicInput& mic, Settings& settings);

}
