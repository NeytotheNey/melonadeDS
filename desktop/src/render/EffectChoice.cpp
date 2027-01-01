#include "render/EffectChoice.h"

#include <iterator>

namespace Frontend
{

namespace
{

// bloom bright passes for light textures, and the shade and sun apply passes that leave the lights that are on lit
const char* const LIGHTS_DEFINE = "LIGHTS";
// bloom bright passes for 3D-only pixels
const char* const ONLY_3D_DEFINE = "ONLY_3D";
// the bloom's last pass without the glow, and that one or the depth of field's with the haze
const char* const NO_GLOW_DEFINE = "NO_GLOW";
const char* const HAZE_DEFINE = "HAZE";

}

const ProgramSetInfo& InfoOf(ProgramSet set)
{
    // in the enum's order
    static const ProgramSetInfo INFOS[] = {
        {"the blur is left out", {}, {"TiltShiftHorizontalPrePassShader", "TiltShiftVerticalPrePassShader"}},
        {"the color boost is left out", {}, {"TiltShiftColorPrePassShader"}},
        {"the glow is left out", {}, {"BloomBrightPrePassShader", "BloomBlurHorizontalPrePassShader", "BloomBlurVerticalPrePassShader"}},
        {"the 2D glows too", {ONLY_3D_DEFINE}, {"BloomBrightPrePassShader"}},
        {"the lights glow like the rest", {LIGHTS_DEFINE}, {"BloomBrightPrePassShader"}},
        {"the lights glow like the rest", {ONLY_3D_DEFINE, LIGHTS_DEFINE}, {"BloomBrightPrePassShader"}},
        {"the vignette is left out", {NO_GLOW_DEFINE}, {"BloomCombinePrePassShader"}},
        {"the glow is left out", {}, {"BloomCombinePrePassShader"}},
        {"the haze is left out", {NO_GLOW_DEFINE, HAZE_DEFINE}, {"BloomCombinePrePassShader"}},
        {"the glow is left out", {HAZE_DEFINE}, {"BloomCombinePrePassShader"}},
        {"the blur is left out", {},
            {"DepthOfFieldFocusShader", "DepthOfFieldRadiusPrePassShader", "DepthOfFieldHorizontalPrePassShader", "DepthOfFieldVerticalPrePassShader"}},
        {"the haze keeps its own pass", {HAZE_DEFINE}, {"DepthOfFieldRadiusPrePassShader", "DepthOfFieldVerticalPrePassShader"}},
        {"the shading is left out", {},
            {"ShadeDownsamplePrePassShader", "ShadeBlurHorizontalPrePassShader", "ShadeBlurVerticalPrePassShader", "ShadeApplyPrePassShader"}},
        {"the lights are shaded too", {LIGHTS_DEFINE}, {"ShadeApplyPrePassShader"}},
        {"the shadows are left out", {}, {"SunMarchPrePassShader", "SunBlurHorizontalPrePassShader", "SunBlurVerticalPrePassShader", "SunApplyPrePassShader"}},
        {"the lights are shadowed too", {LIGHTS_DEFINE}, {"SunApplyPrePassShader"}},
    };
    static_assert(std::size(INFOS) == (size_t)ProgramSet::Count);
    return INFOS[(size_t)set];
}

TiltShiftChoice PickTiltShiftPasses(const std::optional<TiltShift>& tiltShift, ProgramStates& programs)
{
    if (!tiltShift)
        return TiltShiftChoice::None;
    if (tiltShift->HasBlur())
    {
        const BuildState blur = programs.Ask(ProgramSet::TiltShiftBlur);
        if (blur == BuildState::Ready)
            return TiltShiftChoice::Blur;
        if (blur == BuildState::Pending)
            return tiltShift->HasColorBoost() && programs.IsReady(ProgramSet::TiltShiftColor) ? TiltShiftChoice::Color : TiltShiftChoice::None;
    }
    // With no blur only the color boost is left, in one pass, so the boost doesn't jump.
    if (!tiltShift->HasColorBoost())
        return TiltShiftChoice::None;
    const BuildState color = programs.Ask(ProgramSet::TiltShiftColor);
    if (color == BuildState::Ready)
        return TiltShiftChoice::Color;
    return color == BuildState::Pending && programs.IsReady(ProgramSet::TiltShiftBlur) ? TiltShiftChoice::Blur : TiltShiftChoice::None;
}

void LitChoice::Pick(bool isWanted, bool hasLights)
{
    const BuildState state = isWanted ? Programs.Ask(Set) : BuildState::Failed;
    const BuildState lightsState = state != BuildState::Failed && hasLights ? Programs.Ask(LightsSet) : BuildState::Failed;
    Shown = state == BuildState::Ready && (Shown || lightsState != BuildState::Pending);
    Lit = Shown && lightsState == BuildState::Ready;
}

void BloomChoice::Pick(const std::optional<Bloom>& bloom, bool hasDepth, bool isDepthPending)
{
    if (!bloom)
    {
        BrightVariant = 0;
        CombineVariant = NO_COMBINE;
        Glow = Haze = Lights = false;
        ShownBright = NO_BRIGHT;
        return;
    }

    const bool hasGlowPrograms = bloom->HasBloom() && Programs.Ask(ProgramSet::Bloom) != BuildState::Failed;
    const int newBright = hasGlowPrograms ? PickBright(*bloom, hasDepth) : NO_BRIGHT;
    const bool wantsGlow = hasGlowPrograms && !bloom->IsGlowHeld(isDepthPending);
    const bool wantsHaze = bloom->HasHaze() && hasDepth;
    const int wanted = WantedCombine(wantsGlow, wantsHaze);
    const int newCombine = PickCombine(wanted, bloom->HasVignette());

    const bool canGlow = wantsGlow && newBright != NO_BRIGHT && Programs.IsReady(ProgramSet::Bloom);
    Glow = canGlow && newCombine != NO_COMBINE && (newCombine & COMBINE_GLOW);
    Haze = wantsHaze && newCombine != NO_COMBINE && (newCombine & COMBINE_HAZE);
    CombineVariant = Glow || Haze || bloom->HasVignette() ? newCombine : NO_COMBINE;
    BrightVariant = Glow ? newBright : 0;
    Lights = bloom->HasLights() && hasDepth && (wanted & COMBINE_GLOW);
    if (!Glow)
        ShownBright = NO_BRIGHT;
    else if (hasDepth || !bloom->OnlyThreeD)
        ShownBright = newBright;
}

// The bright variant to use now, or NO_BRIGHT to wait for one, as an only-3D glow mustn't light up the 2D meanwhile.
int BloomChoice::PickBright(const Bloom& bloom, bool hasDepth)
{
    int wanted = (bloom.OnlyThreeD ? BRIGHT_ONLY_3D : 0) | (bloom.HasLights() ? BRIGHT_LIGHTS : 0);
    if (wanted == (BRIGHT_ONLY_3D | BRIGHT_LIGHTS) && Programs.Ask(BRIGHT_SETS[wanted]) == BuildState::Failed)
        wanted = BRIGHT_ONLY_3D;
    const BuildState state = wanted == 0 ? BuildState::Ready : Programs.Ask(BRIGHT_SETS[wanted]);
    if (state == BuildState::Failed)
        return 0;
    if (!hasDepth)
    {
        // A frame before the depth waits too, or the glow would go out again when the depth comes
        return state == BuildState::Ready || Glow || !bloom.OnlyThreeD ? 0 : NO_BRIGHT;
    }
    if (state == BuildState::Ready)
        return wanted;
    if (ShownBright != NO_BRIGHT)
        return ShownBright;
    if (!bloom.OnlyThreeD)
        return 0;
    return Programs.IsReady(BRIGHT_SETS[wanted ^ BRIGHT_LIGHTS]) ? wanted ^ BRIGHT_LIGHTS : NO_BRIGHT;
}

// The combine variant for what's wanted, dropping the glow then the haze if a variant doesn't build.
int BloomChoice::WantedCombine(bool wantsGlow, bool wantsHaze)
{
    int wanted = (wantsGlow ? COMBINE_GLOW : 0) | (wantsHaze ? COMBINE_HAZE : 0);
    if ((wanted & COMBINE_GLOW) && Programs.Ask(COMBINE_SETS[wanted]) == BuildState::Failed)
        wanted &= ~COMBINE_GLOW;
    if ((wanted & COMBINE_HAZE) && Programs.Ask(COMBINE_SETS[wanted]) == BuildState::Failed)
        wanted &= ~COMBINE_HAZE;
    return wanted;
}

// The combine variant to use now.
int BloomChoice::PickCombine(int wanted, bool hasVignette)
{
    if (wanted == 0 && !hasVignette)
        return NO_COMBINE;
    const BuildState state = Programs.Ask(COMBINE_SETS[wanted]);
    if (state == BuildState::Failed)
        return NO_COMBINE;
    return state == BuildState::Ready ? wanted : PickBuiltCombine(wanted);
}

// One that has all of [wanted] draws the same picture, else the one that shows keeps what it has.
int BloomChoice::PickBuiltCombine(int wanted)
{
    for (int variant = wanted + 1; variant < (int)std::size(COMBINE_SETS); variant++)
    {
        if ((variant & wanted) == wanted && Programs.IsReady(COMBINE_SETS[variant]))
            return variant;
    }
    return CombineVariant;
}

bool PickHazeInBlur(const std::optional<Bloom>& bloom, const BloomChoice& choice, ProgramStates& programs)
{
    const bool isHazeAlone = bloom && choice.HasHaze() && !choice.HasGlow() && !bloom->HasVignette();
    return isHazeAlone && programs.Ask(ProgramSet::DepthOfFieldHaze) == BuildState::Ready;
}

}
