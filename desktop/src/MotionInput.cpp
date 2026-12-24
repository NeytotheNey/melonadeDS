#include "MotionInput.h"

#include <cstdio>

#include "Input.h"

namespace Frontend
{

std::optional<MotionSample> MotionInput::Update(bool isWanted)
{
    std::optional<MotionSample> pad = Pads.ReadMotion(isWanted);
    bool wantsBuiltIn = isWanted && !pad && BuiltIn;
    if (BuiltIn)
        BuiltIn->SetWanted(wantsBuiltIn);
    std::optional<MotionSample> own = wantsBuiltIn ? BuiltIn->Latest() : std::nullopt;

    Source source = !isWanted ? Source::None : pad ? Source::Controller : own ? Source::BuiltIn : Source::Rest;
    if (source != Last && isWanted)
        printf("motion: %s\n", pad ? "from a controller" : own ? "from the computer's own sensor" : "no sensor yet, the DS lies still");
    Last = source;
    if (!isWanted)
        return std::nullopt;
    // a handheld's axes are the DS's: right, up the screen, out of the screen
    return pad ? DsMotionFromController(*pad) : own.value_or(MOTION_AT_REST);
}

}
