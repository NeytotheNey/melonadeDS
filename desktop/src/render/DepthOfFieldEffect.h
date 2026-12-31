// Port of DepthOfFieldEffect.kt: a script's depth of field, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include "render/EffectPrograms.h"
#include "render/PassChain.h"

namespace Frontend
{

class DepthOfFieldEffect
{
public:
    // the blur's two passes, and the focus pass with two 1 x 1 targets: each frame's focus is drawn into one from the last frame's in the other
    struct DepthOfFieldPasses
    {
        explicit DepthOfFieldPasses(const ProgramList& programs) : Horizontal(programs[0]), Vertical(programs[1]), Focus(programs[2]) {}

        EffectPass Horizontal, Vertical, Focus;
        PassTarget FocusTargets[2];
        // the focus target written next, and the focus passes run, as every other one ages a hold
        int NextFocus = 0;
        unsigned FocusFrameCount = 0;
        // Whether the focus targets restart as no focus: when new, and after frames without depth of field.
        bool NeedsFocusClear = true;
    };

    explicit DepthOfFieldEffect(EffectPrograms& programs) : Passes(programs, ProgramSet::DepthOfField) {}

    // the passes, null while their programs are built and if that failed
    DepthOfFieldPasses* GetPasses() { return Passes.Get(); }
    // the next frame with a depth of field picks its focus afresh
    void MarkFocusStale();
    bool Render(PassChain& chain, DepthOfFieldPasses& passes, const DepthOfField& depthOfField, const FrameView& frame, bool isBottomScreenWide);

private:
    EffectPasses<DepthOfFieldPasses> Passes;
};

}
