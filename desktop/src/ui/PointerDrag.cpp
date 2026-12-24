#include "PointerDrag.h"

#include "imgui.h"

namespace Ui
{

PointerDrag ItemPointerDrag()
{
    bool isHeld = ImGui::IsItemActive();
    if (!isHeld && !ImGui::IsItemDeactivated())
        return PointerDrag::None;
    if (!ImGui::IsMousePosValid())
        return PointerDrag::Lost;
    return isHeld ? PointerDrag::Held : PointerDrag::LetGo;
}

}
