// EffectChoiceTest.kt, case for case: what a script's effects are drawn with while their programs are built
#include <algorithm>
#include <map>

#include "Test.h"
#include "render/EffectChoice.h"

using namespace Frontend;

namespace
{

class FakePrograms : public ProgramStates
{
public:
    std::map<ProgramSet, BuildState> States;

    BuildState Ask(ProgramSet set) override { return States.try_emplace(set, BuildState::Pending).first->second; }
    bool IsReady(ProgramSet set) override { return WasAsked(set) && States[set] == BuildState::Ready; }

    bool WasAsked(ProgramSet set) const { return States.contains(set); }
    void Finish(std::initializer_list<ProgramSet> sets) { Set(sets, BuildState::Ready); }
    void Fail(std::initializer_list<ProgramSet> sets) { Set(sets, BuildState::Failed); }
    // finishes all that was asked for
    void FinishAsked()
    {
        for (auto& [set, state] : States)
            state = BuildState::Ready;
    }

private:
    void Set(std::initializer_list<ProgramSet> sets, BuildState state)
    {
        for (ProgramSet set : sets)
            States[set] = state;
    }
};

const Bloom GLOW {.Strength = 1, .Threshold = 0.6f, .Radius = 4, .VignetteSize = 0.5f};

Bloom With(Bloom bloom, float Bloom::* field, float value)
{
    bloom.*field = value;
    return bloom;
}

Bloom WithLights(Bloom bloom)
{
    bloom.Lights = true;
    return bloom;
}

Bloom OfAll(Bloom bloom)
{
    bloom.OnlyThreeD = false;
    return bloom;
}

const Bloom NOTHING = With(GLOW, &Bloom::Strength, 0);

struct Fixture
{
    FakePrograms Programs;
    BloomChoice Choice {Programs};
    LitChoice Shade {Programs, ProgramSet::Shade, ProgramSet::ShadeLights};

    void Pick(const std::optional<Bloom>& bloom, bool hasDepth = true, bool isDepthPending = false) { Choice.Pick(bloom, hasDepth, isDepthPending); }

    // draws [bloom] until everything it asks for is built
    void Show(const Bloom& bloom, bool hasDepth = true)
    {
        for (int i = 0; i < 3; i++)
        {
            Pick(bloom, hasDepth);
            Programs.FinishAsked();
        }
        Pick(bloom, hasDepth);
    }

    bool PickHazeInBlur(const Bloom& bloom)
    {
        Pick(bloom);
        return Frontend::PickHazeInBlur(bloom, Choice, Programs);
    }

    void PickWithShade(const std::optional<Bloom>& bloom, bool isDepthPending = false)
    {
        Pick(bloom, true, isDepthPending);
        Shade.Pick(true, Choice.HasLights());
    }

    bool IsNothingDrawn() const { return Choice.Combine() == NO_COMBINE && !Choice.HasGlow() && !Choice.HasHaze() && Choice.Bright() == 0; }
    bool IsShade(bool isShown, bool leavesLights) const { return Shade.IsShown() == isShown && Shade.LeavesLights() == leavesLights; }
};

bool HasDefine(ProgramSet set, const char* define)
{
    const std::vector<std::string>& defines = InfoOf(set).Defines;
    return std::find(defines.begin(), defines.end(), define) != defines.end();
}

const TiltShift BLUR {.Top = 1, .Bottom = 1, .Center = 0.5f, .Width = 0.2f, .Radius = 2, .Saturation = 1.2f, .Color = {}};

}

TEST(EffectChoiceTest, theVariantsHaveTheirBitsDefines)
{
    for (int variant = 0; variant < 4; variant++)
    {
        CHECK_EQ((variant & BRIGHT_ONLY_3D) != 0, HasDefine(BRIGHT_SETS[variant], "ONLY_3D"));
        CHECK_EQ((variant & BRIGHT_LIGHTS) != 0, HasDefine(BRIGHT_SETS[variant], "LIGHTS"));
        CHECK_EQ((variant & COMBINE_GLOW) == 0, HasDefine(COMBINE_SETS[variant], "NO_GLOW"));
        CHECK_EQ((variant & COMBINE_HAZE) != 0, HasDefine(COMBINE_SETS[variant], "HAZE"));
    }
}

TEST(EffectChoiceTest, noBloomAsksForNothing)
{
    Fixture f;
    f.Pick(std::nullopt);
    CHECK(f.IsNothingDrawn());
    CHECK(f.Programs.States.empty());
}

TEST(EffectChoiceTest, aGlowWaitsForAllItsPrograms)
{
    Fixture f;
    f.Pick(GLOW);
    CHECK_EQ(3, (int)f.Programs.States.size());
    CHECK(f.Programs.WasAsked(ProgramSet::Bloom) && f.Programs.WasAsked(ProgramSet::BrightOnly3D) && f.Programs.WasAsked(ProgramSet::CombineGlow));
    for (ProgramSet set : {ProgramSet::CombineGlow, ProgramSet::Bloom})
    {
        f.Programs.Finish({set});
        f.Pick(GLOW);
        CHECK(f.IsNothingDrawn());
    }
    f.Programs.Finish({ProgramSet::BrightOnly3D});
    f.Pick(GLOW);
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(BRIGHT_ONLY_3D, f.Choice.Bright());
    CHECK_EQ(COMBINE_GLOW, f.Choice.Combine());
}

TEST(EffectChoiceTest, aGlowStaysOnWhileTheHazesVariantIsBuilt)
{
    Fixture f;
    f.Show(GLOW);
    const Bloom withHaze = With(GLOW, &Bloom::Haze, 0.5f);
    f.Pick(withHaze);
    CHECK(f.Choice.HasGlow());
    CHECK(!f.Choice.HasHaze());
    CHECK_EQ(COMBINE_GLOW, f.Choice.Combine());
    f.Programs.FinishAsked();
    f.Pick(withHaze);
    CHECK(f.Choice.HasGlow());
    CHECK(f.Choice.HasHaze());
    CHECK_EQ(COMBINE_GLOW | COMBINE_HAZE, f.Choice.Combine());
}

TEST(EffectChoiceTest, aHazeStaysOnWhileTheGlowIsBuilt)
{
    Fixture f;
    f.Show(With(NOTHING, &Bloom::Haze, 0.5f));
    // Built for a glow before, which mustn't take the haze's place
    f.Programs.Finish({ProgramSet::CombineGlow});
    const Bloom withGlow = With(GLOW, &Bloom::Haze, 0.5f);
    f.Pick(withGlow);
    CHECK(f.Choice.HasHaze());
    CHECK(!f.Choice.HasGlow());
    CHECK_EQ(COMBINE_HAZE, f.Choice.Combine());
    f.Programs.FinishAsked();
    f.Pick(withGlow);
    CHECK(f.Choice.HasHaze());
    CHECK(f.Choice.HasGlow());
}

TEST(EffectChoiceTest, theHazeStaysOnWhileItsVariantOfTheBlurIsBuilt)
{
    Fixture f;
    const Bloom haze = With(NOTHING, &Bloom::Haze, 0.5f);
    // nothing to take over before the combine pass has the haze
    CHECK(!f.PickHazeInBlur(haze));
    CHECK(!f.Programs.WasAsked(ProgramSet::DepthOfFieldHaze));
    f.Programs.FinishAsked();
    CHECK(!f.PickHazeInBlur(haze));
    CHECK_EQ(COMBINE_HAZE, f.Choice.Combine());
    f.Programs.FinishAsked();
    CHECK(f.PickHazeInBlur(haze));
    // for when the depth of field stops
    CHECK_EQ(COMBINE_HAZE, f.Choice.Combine());
}

TEST(EffectChoiceTest, theBlurKeepsTheHazeUntilAGlowShows)
{
    Fixture f;
    f.Show(With(NOTHING, &Bloom::Haze, 0.5f));
    f.Programs.Finish({ProgramSet::DepthOfFieldHaze});
    const Bloom withGlow = With(GLOW, &Bloom::Haze, 0.5f);
    CHECK(f.PickHazeInBlur(withGlow));
    f.Programs.Finish({ProgramSet::CombineGlowHaze});
    CHECK(f.PickHazeInBlur(withGlow));
    f.Programs.FinishAsked();
    CHECK(!f.PickHazeInBlur(withGlow));
    CHECK(f.Choice.HasGlow() && f.Choice.HasHaze());
}

TEST(EffectChoiceTest, theBlurLeavesTheHazeToAVignettesPass)
{
    Fixture f;
    const Bloom haze = With(NOTHING, &Bloom::Haze, 0.5f);
    f.Show(haze);
    f.Programs.Finish({ProgramSet::DepthOfFieldHaze});
    CHECK(!f.PickHazeInBlur(With(haze, &Bloom::Vignette, 0.4f)));
    CHECK_EQ(COMBINE_HAZE, f.Choice.Combine());
    CHECK(!f.PickHazeInBlur(NOTHING));
}

TEST(EffectChoiceTest, aHazeVariantOfTheBlurThatFailsLeavesItToTheCombinePass)
{
    Fixture f;
    const Bloom haze = With(NOTHING, &Bloom::Haze, 0.5f);
    f.Show(haze);
    f.Programs.Fail({ProgramSet::DepthOfFieldHaze});
    CHECK(!f.PickHazeInBlur(haze));
    CHECK(f.Choice.HasHaze());
}

TEST(EffectChoiceTest, aVariantWithMoreDrawsLessUntilTheRightOneIsBuilt)
{
    Fixture f;
    f.Show(With(GLOW, &Bloom::Haze, 0.5f));
    f.Pick(GLOW);
    CHECK(f.Choice.HasGlow());
    CHECK(!f.Choice.HasHaze());
    CHECK_EQ(COMBINE_GLOW | COMBINE_HAZE, f.Choice.Combine());
    f.Programs.FinishAsked();
    f.Pick(GLOW);
    CHECK_EQ(COMBINE_GLOW, f.Choice.Combine());
}

TEST(EffectChoiceTest, theVignetteStaysOnThroughEveryChange)
{
    Fixture f;
    const Bloom vignette = With(NOTHING, &Bloom::Vignette, 0.4f);
    f.Show(vignette);
    for (const Bloom& next : {With(GLOW, &Bloom::Vignette, 0.4f), With(vignette, &Bloom::Haze, 0.5f), vignette})
    {
        f.Pick(next);
        CHECK(f.Choice.Combine() != NO_COMBINE);
        f.Programs.FinishAsked();
    }
}

TEST(EffectChoiceTest, aVariantThatShowedTheGlowAddsNoneOnceItIsOff)
{
    Fixture f;
    f.Show(GLOW);
    f.Pick(With(NOTHING, &Bloom::Vignette, 0.4f));
    CHECK_EQ(COMBINE_GLOW, f.Choice.Combine());
    CHECK(!f.Choice.HasGlow());
    f.Pick(With(NOTHING, &Bloom::Haze, 0.5f));
    CHECK(f.IsNothingDrawn());
}

TEST(EffectChoiceTest, anOnly3dGlowDoesNotLightThe2dWhileItsVariantIsBuilt)
{
    Fixture f;
    f.Pick(GLOW);
    f.Programs.Finish({ProgramSet::Bloom, ProgramSet::CombineGlow});
    f.Pick(GLOW);
    CHECK(f.IsNothingDrawn());
    // Nor in the frames before the depth
    f.Pick(GLOW, false);
    CHECK(f.IsNothingDrawn());
}

TEST(EffectChoiceTest, aGlowOfAllStaysOnWhenItBecomesOnly3d)
{
    Fixture f;
    f.Show(OfAll(GLOW));
    CHECK_EQ(0, f.Choice.Bright());
    f.Pick(GLOW);
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(0, f.Choice.Bright());
    f.Pick(GLOW);
    CHECK(f.Choice.HasGlow());
    f.Programs.FinishAsked();
    f.Pick(GLOW);
    CHECK_EQ(BRIGHT_ONLY_3D, f.Choice.Bright());
}

TEST(EffectChoiceTest, aGlowKeepsItsVariantWhileTheLightsOneIsBuilt)
{
    Fixture f;
    f.Show(GLOW);
    f.Pick(WithLights(GLOW));
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(BRIGHT_ONLY_3D, f.Choice.Bright());
    f.Programs.FinishAsked();
    f.Pick(WithLights(GLOW));
    CHECK_EQ(BRIGHT_ONLY_3D | BRIGHT_LIGHTS, f.Choice.Bright());
}

TEST(EffectChoiceTest, anOnly3dGlowStartsWithTheOtherOnly3dVariant)
{
    Fixture f;
    f.Show(WithLights(GLOW));
    f.Pick(std::nullopt);
    f.Pick(GLOW);
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(BRIGHT_ONLY_3D | BRIGHT_LIGHTS, f.Choice.Bright());
}

TEST(EffectChoiceTest, withoutDepthTheGlowIsOfAll)
{
    Fixture f;
    f.Show(GLOW, false);
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(0, f.Choice.Bright());
    // As when the lights are added there
    f.Pick(WithLights(GLOW), false);
    CHECK(f.Choice.HasGlow());
}

TEST(EffectChoiceTest, aPendingDepthHoldsTheGlow)
{
    Fixture f;
    const Bloom withVignette = With(GLOW, &Bloom::Vignette, 0.4f);
    f.Show(withVignette);
    f.Pick(withVignette, false, true);
    CHECK(!f.Choice.HasGlow());
    CHECK(f.Choice.Combine() != NO_COMBINE);
    f.Pick(OfAll(GLOW), false, true);
    CHECK(f.Choice.HasGlow());
}

TEST(EffectChoiceTest, failedVariantsDropWhatTheyAdd)
{
    Fixture f;
    const Bloom withLights = WithLights(GLOW);
    f.Programs.Fail({ProgramSet::CombineGlowHaze, ProgramSet::BrightOnly3DLights});
    f.Programs.Finish({ProgramSet::Bloom, ProgramSet::CombineHaze, ProgramSet::CombineGlow, ProgramSet::BrightOnly3D});
    f.Pick(With(withLights, &Bloom::Haze, 0.5f));
    CHECK_EQ(COMBINE_HAZE, f.Choice.Combine());
    CHECK(!f.Choice.HasGlow());
    f.Pick(withLights);
    CHECK_EQ(COMBINE_GLOW, f.Choice.Combine());
    CHECK_EQ(BRIGHT_ONLY_3D, f.Choice.Bright());
    f.Programs.Fail({ProgramSet::BrightOnly3D});
    f.Pick(withLights);
    CHECK(f.Choice.HasGlow());
    CHECK_EQ(0, f.Choice.Bright());
    f.Programs.Fail({ProgramSet::Bloom});
    f.Pick(withLights);
    CHECK(f.IsNothingDrawn());
}

TEST(EffectChoiceTest, aShadeThatStartsWithLightsWaitsForBothSets)
{
    Fixture f;
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.Programs.WasAsked(ProgramSet::Shade) && f.Programs.WasAsked(ProgramSet::ShadeLights));
    f.Programs.Finish({ProgramSet::Shade});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(false, false));
    // The glow's own programs are still built
    f.Programs.Finish({ProgramSet::ShadeLights});
    f.PickWithShade(WithLights(GLOW));
    CHECK(!f.Choice.HasGlow());
    CHECK(f.IsShade(true, true));
    f.Programs.FinishAsked();
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.Choice.HasGlow());
    CHECK(f.IsShade(true, true));
}

TEST(EffectChoiceTest, aShadeThatShowsStaysOnWhileItsLightsSetIsBuilt)
{
    Fixture f;
    f.Programs.Finish({ProgramSet::Shade});
    f.PickWithShade(GLOW);
    CHECK(f.IsShade(true, false));
    CHECK(!f.Programs.WasAsked(ProgramSet::ShadeLights));
    for (int i = 0; i < 2; i++)
    {
        f.PickWithShade(WithLights(GLOW));
        CHECK(f.IsShade(true, false));
    }
    f.Programs.Finish({ProgramSet::ShadeLights});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(true, true));
    f.PickWithShade(std::nullopt);
    CHECK(f.IsShade(true, false));
}

TEST(EffectChoiceTest, aShadeThatStoppedWaitsAgain)
{
    Fixture f;
    f.Programs.Finish({ProgramSet::Shade});
    f.PickWithShade(std::nullopt);
    f.Shade.Pick(false, false);
    CHECK(f.IsShade(false, false));
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(false, false));
}

TEST(EffectChoiceTest, failedSetsLeaveThePlainShadeOrNone)
{
    Fixture f;
    f.Programs.Finish({ProgramSet::Shade});
    f.Programs.Fail({ProgramSet::ShadeLights});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(true, false));
    f.Programs.Fail({ProgramSet::Shade});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(false, false));
}

TEST(EffectChoiceTest, aGlowThatNeverComesLeavesNoLightsLit)
{
    Fixture f;
    f.Programs.Finish({ProgramSet::Shade, ProgramSet::ShadeLights});
    f.PickWithShade(WithLights(GLOW), true);
    CHECK(f.IsShade(true, false));
    f.Programs.Fail({ProgramSet::CombineGlow});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(true, false));
    f.Programs.States.erase(ProgramSet::CombineGlow);
    f.Programs.Fail({ProgramSet::Bloom});
    f.PickWithShade(WithLights(GLOW));
    CHECK(f.IsShade(true, false));
    f.Pick(WithLights(GLOW), false);
    CHECK(!f.Choice.HasLights());
}

TEST(EffectChoiceTest, tiltShiftWaitsForItsPrograms)
{
    FakePrograms programs;
    CHECK(PickTiltShiftPasses(std::nullopt, programs) == TiltShiftChoice::None);
    CHECK(programs.States.empty());
    CHECK(PickTiltShiftPasses(BLUR, programs) == TiltShiftChoice::None);
    CHECK(programs.States.size() == 1 && programs.WasAsked(ProgramSet::TiltShiftBlur));
    programs.FinishAsked();
    CHECK(PickTiltShiftPasses(BLUR, programs) == TiltShiftChoice::Blur);
}

TEST(EffectChoiceTest, theColorBoostStaysOnWhileTheOtherPassesAreBuilt)
{
    FakePrograms programs;
    TiltShift noBoost = BLUR, colorOnly = BLUR;
    noBoost.Saturation = 1;
    colorOnly.Radius = 0;
    programs.Finish({ProgramSet::TiltShiftColor});
    CHECK(PickTiltShiftPasses(BLUR, programs) == TiltShiftChoice::Color);
    CHECK(PickTiltShiftPasses(noBoost, programs) == TiltShiftChoice::None);
    programs.States.clear();
    programs.Finish({ProgramSet::TiltShiftBlur});
    CHECK(PickTiltShiftPasses(colorOnly, programs) == TiltShiftChoice::Blur);
    programs.FinishAsked();
    CHECK(PickTiltShiftPasses(colorOnly, programs) == TiltShiftChoice::Color);
}

TEST(EffectChoiceTest, aFailedBlurLeavesTheColorBoost)
{
    FakePrograms programs;
    programs.Fail({ProgramSet::TiltShiftBlur});
    programs.Finish({ProgramSet::TiltShiftColor});
    CHECK(PickTiltShiftPasses(BLUR, programs) == TiltShiftChoice::Color);
    programs.Fail({ProgramSet::TiltShiftColor});
    CHECK(PickTiltShiftPasses(BLUR, programs) == TiltShiftChoice::None);
}
