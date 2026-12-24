// The console's own settings in the menus: the BIOS, the console type and the JIT.
#pragma once

namespace Ui { struct Host; }

namespace Frontend
{

// After BindHost, whose ChangeSetting it extends.
void BindSystem(Ui::Host& host);

}
