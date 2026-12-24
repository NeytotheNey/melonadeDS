#include "ScreenStack.h"

namespace Ui
{

Screen* CoveredScreen(const std::vector<std::unique_ptr<Screen>>& stack)
{
    for (size_t i = stack.size(); i > 1 && stack[i - 1]->IsDialog(); i--)
    {
        if (stack[i - 2]->ShowsCovered())
            return stack[i - 2].get();
    }
    return nullptr;
}

bool HidesGame(const std::vector<std::unique_ptr<Screen>>& stack)
{
    if (stack.empty())
        return false;
    const Screen* covered = CoveredScreen(stack);
    return !(covered ? covered : stack.back().get())->Overlay();
}

}
