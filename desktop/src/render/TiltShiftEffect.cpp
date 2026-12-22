#include "render/TiltShiftEffect.h"

#include <cstdio>

namespace Frontend
{

TiltShiftEffect::TiltShiftEffect()
    : TiltShiftPassesBuilt([this] { return BuildTiltShiftPasses(); }),
      TiltShiftColorPass([this] { return BuildTiltShiftColorPass(); })
{
}

std::unique_ptr<TiltShiftEffect::TiltShiftPasses> TiltShiftEffect::BuildTiltShiftPasses()
{
    std::unique_ptr<Shader> horizontal = CreateShaderProgramOrNull(FindShader("TiltShiftHorizontalPrePassShader"));
    std::unique_ptr<Shader> vertical = CreateShaderProgramOrNull(FindShader("TiltShiftVerticalPrePassShader"));
    if (!horizontal || !vertical)
    {
        // The frame is drawn without the blur rather than not at all (what did build goes with the unique_ptrs)
        fprintf(stderr, "tilt-shift shaders failed to build, so the blur is left out\n");
        return nullptr;
    }
    auto passes = std::make_unique<TiltShiftPasses>();
    passes->Horizontal = std::make_unique<PrePass>(std::move(horizontal), 1, false);
    passes->Vertical = std::make_unique<PrePass>(std::move(vertical), 1, false);
    return passes;
}

std::unique_ptr<PrePass> TiltShiftEffect::BuildTiltShiftColorPass()
{
    std::unique_ptr<Shader> shader = CreateShaderProgramOrNull(FindShader("TiltShiftColorPrePassShader"));
    if (!shader)
    {
        fprintf(stderr, "tilt-shift color shader failed to build, so the color boost is left out\n");
        return nullptr;
    }
    return std::make_unique<PrePass>(std::move(shader), 1, false);
}

}
