// Port of DepthOfFieldEffect.kt: a script's depth of field, one of VideoFilterPipeline's effects; UI thread, GL current.
#pragma once

#include <memory>

#include "render/PassChain.h"

namespace Frontend
{

class DepthOfFieldEffect
{
public:
    // the focus pass's two 1 x 1 targets, read and written in turns each frame, then the blur's two directions
    struct DepthOfFieldPasses;

    DepthOfFieldEffect();
    ~DepthOfFieldEffect();
    DepthOfFieldEffect(const DepthOfFieldEffect&) = delete;
    DepthOfFieldEffect& operator=(const DepthOfFieldEffect&) = delete;

    // the passes, built on the first ask; null if they can't be built
    DepthOfFieldPasses* GetPasses();
    // the next frame with a depth of field picks its focus afresh
    void MarkFocusStale();
    bool Render(PassChain& chain, DepthOfFieldPasses& passes, const DepthOfField& depthOfField, const FrameView& frame, bool isBottomScreenWide);

private:
    std::unique_ptr<DepthOfFieldPasses> BuildDepthOfFieldPasses();

    // built the first time a script asks for a depth of field
    BuiltOnce<DepthOfFieldPasses> DepthOfFieldPassesBuilt;
};

}
