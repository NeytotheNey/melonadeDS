// Port of DepthOfFieldEffect.kt: a script's depth of field, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include "render/EffectPrograms.h"
#include "render/PassChain.h"

namespace Frontend
{

class DepthOfFieldEffect
{
public:
    // the focus pass with two 1 x 1 targets, each frame's focus drawn into one from the last frame's in the other, then the radius and the blur's two passes
    struct DepthOfFieldPasses
    {
        explicit DepthOfFieldPasses(const ProgramList& programs) : Focus(programs[0]), Radius(programs[1]), Horizontal(programs[2]), Vertical(programs[3]) {}

        EffectPass Focus, Radius, Horizontal, Vertical;
        PassTarget FocusTargets[2];
        // the focus target written next, and the focus passes run, as every other one ages a hold
        int NextFocus = 0;
        unsigned FocusFrameCount = 0;
        // Whether the focus targets restart as no focus: when new, and after frames without depth of field.
        bool NeedsFocusClear = true;
    };

    explicit DepthOfFieldEffect(EffectPrograms& programs) : Passes(programs, ProgramSet::DepthOfField), WithHaze(programs, ProgramSet::DepthOfFieldHaze) {}

    // the passes, null while their programs are built and if that failed
    DepthOfFieldPasses* GetPasses() { return Passes.Get(); }
    // the next frame with a depth of field picks its focus afresh
    void MarkFocusStale();
    // with [haze] its haze is drawn too (PickHazeInBlur)
    bool Render(PassChain& chain, DepthOfFieldPasses& passes, const DepthOfField& depthOfField, const FrameView& frame, bool isBottomScreenWide,
        const Bloom* haze);

private:
    // the passes that take the haze too, which write the same targets as the ones without
    struct HazePasses
    {
        explicit HazePasses(const ProgramList& programs) : Radius(programs[0]), Vertical(programs[1]) {}

        EffectPass Radius, Vertical;
    };

    EffectPasses<DepthOfFieldPasses> Passes;
    EffectPasses<HazePasses> WithHaze;
};

}
