// The controllers in the menus: the input mapping and the rumble setting.
#pragma once

namespace Ui { struct Host; }

namespace Frontend
{

class Input;
class Settings;

// After BindHost, whose ChangeSetting it extends; all of them must outlive the last callback.
void BindInput(Ui::Host& host, Input& input, Settings& settings);

}
