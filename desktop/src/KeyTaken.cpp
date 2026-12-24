#include "KeyTaken.h"

#include <algorithm>

namespace Frontend
{

bool IsKeyTaken(const DeviceProfile& keyboard, const std::set<InputPart>& held, const InputPart& pressed)
{
    const InputPart ctrl {InputPart::Kind::Key, SDLK_LCTRL, 0};
    auto isAny = [&](const auto& matches)
    {
        return std::any_of(keyboard.Map.begin(), keyboard.Map.end(),
            [&](const ActionBinding& pair) { return matches(pair.Primary) || matches(pair.Alt); });
    };
    bool needsCtrl = held.count(ctrl) != 0 && !isAny([&](const Binding& b) { return b == Binding {{ctrl}}; });
    return isAny([&](const Binding& b)
    {
        auto has = [&](const InputPart& part) { return std::find(b.Parts.begin(), b.Parts.end(), part) != b.Parts.end(); };
        return has(pressed) && (!needsCtrl || has(ctrl))
            && std::all_of(b.Parts.begin(), b.Parts.end(), [&](const InputPart& part) { return held.count(part) != 0; });
    });
}

}
