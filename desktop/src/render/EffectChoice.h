// Port of EffectChoice.kt, with EffectPrograms.kt's ProgramSet: which passes draw a script's effects while their programs are built; no GL.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "render/PresentFrame.h"

namespace Frontend
{

// programs a Lua effect only uses together
enum class ProgramSet
{
    TiltShiftBlur, TiltShiftColor,
    Bloom, BrightOnly3D, BrightLights, BrightOnly3DLights,
    Combine, CombineGlow, CombineHaze, CombineGlowHaze,
    DepthOfField, DepthOfFieldHaze,
    Shade, ShadeLights,
    Sun, SunLights,
    Count
};

struct ProgramSetInfo
{
    // what a failed build leaves out
    const char* Failure;
    std::vector<std::string> Defines;
    // the shaders in the order the set's passes take them
    std::vector<const char*> Shaders;
};

const ProgramSetInfo& InfoOf(ProgramSet set);

enum class BuildState { Pending, Ready, Failed };

// what the choice of passes goes by
class ProgramStates
{
public:
    virtual ~ProgramStates() = default;
    // starts the build on the first call
    virtual BuildState Ask(ProgramSet set) = 0;
    // whether [set] can be used, without asking for it
    virtual bool IsReady(ProgramSet set) = 0;
};

// the bright pass's variants that read the frame's depth, as bits; 0 is the pass that doesn't
constexpr int BRIGHT_ONLY_3D = 1;
constexpr int BRIGHT_LIGHTS = 2;
// the combine pass's variants, as bits; -1 is no combine pass
constexpr int COMBINE_GLOW = 1;
constexpr int COMBINE_HAZE = 2;
constexpr int NO_COMBINE = -1;

// The programs of each bright and combine variant, by its bits; the bright pass without depth is one of ProgramSet::Bloom.
constexpr ProgramSet BRIGHT_SETS[] = {ProgramSet::Bloom, ProgramSet::BrightOnly3D, ProgramSet::BrightLights, ProgramSet::BrightOnly3DLights};
constexpr ProgramSet COMBINE_SETS[] = {ProgramSet::Combine, ProgramSet::CombineGlow, ProgramSet::CombineHaze, ProgramSet::CombineGlowHaze};

enum class TiltShiftChoice { None, Blur, Color };

// The passes that draw [tiltShift]; while one kind is built, the other keeps the color boost on, as both boost alike.
TiltShiftChoice PickTiltShiftPasses(const std::optional<TiltShift>& tiltShift, ProgramStates& programs);

// The passes of the shading (ProgramSet::Shade) or the sun shadows, whose [lightsSet] leaves the bloom's lights lit.
class LitChoice
{
public:
    LitChoice(ProgramStates& programs, ProgramSet set, ProgramSet lightsSet) : Programs(programs), Set(set), LightsSet(lightsSet) {}

    // Picks for the frame about to be drawn; an effect that starts waits for LightsSet, or its lights would be dark first and then jump to lit.
    void Pick(bool isWanted, bool hasLights);
    // whether the frame has the effect
    bool IsShown() const { return Shown; }
    // whether LightsSet draws it
    bool LeavesLights() const { return Lit; }

private:
    ProgramStates& Programs;
    const ProgramSet Set, LightsSet;
    bool Shown = false, Lit = false;
};

// The variants that draw a script's glow, haze and vignette: while one is built, what already shows stays on through an older one.
class BloomChoice
{
public:
    explicit BloomChoice(ProgramStates& programs) : Programs(programs) {}

    // picks for the frame about to be drawn, after the last pick's was
    void Pick(const std::optional<Bloom>& bloom, bool hasDepth, bool isDepthPending);

    // the bright pass's variant, for a frame with HasGlow
    int Bright() const { return BrightVariant; }
    // The combine pass's variant, or NO_COMBINE; it can have the glow or the haze when the frame has none, which then add nothing.
    int Combine() const { return CombineVariant; }
    bool HasGlow() const { return Glow; }
    bool HasHaze() const { return Haze; }
    // Whether the glow has lights, which the shading and the sun shadows leave lit; also while its programs are still built, so the lights don't jump when it starts.
    bool HasLights() const { return Lights; }

private:
    static constexpr int NO_BRIGHT = -1;

    int PickBright(const Bloom& bloom, bool hasDepth);
    int WantedCombine(bool wantsGlow, bool wantsHaze);
    int PickCombine(int wanted, bool hasVignette);
    int PickBuiltCombine(int wanted);

    ProgramStates& Programs;
    int BrightVariant = 0;
    int CombineVariant = NO_COMBINE;
    bool Glow = false, Haze = false, Lights = false;
    // the last bright variant that drew the glow the script asked for, so none while an only-3D glow had no depth yet
    int ShownBright = NO_BRIGHT;
};

// Whether the depth of field's vertical pass draws the haze that [choice] picked; a glow and a vignette go over the haze, so with one the combine pass draws it.
bool PickHazeInBlur(const std::optional<Bloom>& bloom, const BloomChoice& choice, ProgramStates& programs);

}
