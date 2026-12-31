// Port of TiltShiftEffect.kt: a script's tilt-shift blur and color boost, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include "render/EffectPrograms.h"

namespace Frontend
{

class TiltShiftEffect
{
public:
    struct TiltShiftPasses
    {
        explicit TiltShiftPasses(const ProgramList& programs) : Horizontal(programs[0]), Vertical(programs[1]) {}

        EffectPass Horizontal, Vertical;
    };

    explicit TiltShiftEffect(EffectPrograms& programs)
        : BlurPasses(programs, ProgramSet::TiltShiftBlur), ColorPass(programs, ProgramSet::TiltShiftColor) {}

    // the blur's passes, null while their programs are built and if that failed
    TiltShiftPasses* GetPasses() { return BlurPasses.Get(); }
    // the same for the color boost's one pass
    PrePass* GetColorPass() { return ColorPass.Get(); }

private:
    EffectPasses<TiltShiftPasses> BlurPasses;
    // for a script that only asks for the color boost right now, which needs none of the above
    EffectPasses<EffectPass> ColorPass;
};

}
