// The drag of an ImGui item that's dragged itself (a slider's bar, the library's picture), as opposed to DragScroll's lists.
#pragma once

namespace Ui
{

// Lost: ended without a place, as when the window lost its focus under the finger, so where the pointer is says nothing
enum class PointerDrag { None, Held, LetGo, Lost };

// after the item, in each frame
PointerDrag ItemPointerDrag();

}
