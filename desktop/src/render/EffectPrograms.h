// Port of EffectPrograms.kt: the Lua effects' programs, for all surfaces of a Presenter and whatever filter they have; UI thread.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "render/BackgroundBuild.h"
#include "render/EffectChoice.h"
#include "render/PrePass.h"

namespace Frontend
{

// a set's programs in its order; the passes that use them keep them too
using ProgramList = std::vector<std::shared_ptr<Shader>>;

class EffectPrograms : public ProgramStates
{
public:
    // [build] makes a set's programs, null if one fails, on the thread that [startBuild] hands it to
    EffectPrograms(std::function<std::unique_ptr<ProgramList>(ProgramSet)> build, std::function<void(std::shared_ptr<BackgroundTask>)> startBuild)
        : Build(std::move(build)), StartBuild(std::move(startBuild)) {}

    BuildState Ask(ProgramSet set) override;
    bool IsReady(ProgramSet set) override;
    // the programs of [set], asked for if they weren't; null while they're built and if that failed
    const ProgramList* Get(ProgramSet set);
    // counts the sets that finished, so a frame drawn before one did is known
    int FinishedBuilds() const { return Finished; }
    // Lets go of the programs; a build that still runs deletes its own when it's done.
    void Delete();

    // whether a set was still being built when it was asked for, since this was last set to false
    bool IsPending = false;
    // for window shots, which have every effect: Ask waits for the build
    bool WaitsForBuilds = false;

private:
    // a set's build while it runs, then its programs; no state before the first ask
    struct Slot
    {
        std::optional<BuildState> State;
        std::shared_ptr<BackgroundBuild<ProgramList>> Running;
        std::unique_ptr<ProgramList> Programs;
    };

    void Update(Slot& slot);

    const std::function<std::unique_ptr<ProgramList>(ProgramSet)> Build;
    const std::function<void(std::shared_ptr<BackgroundTask>)> StartBuild;
    std::array<Slot, (size_t)ProgramSet::Count> Slots;
    int Finished = 0;
};

// A pipeline's passes with the programs of [set], made when those are ready.
template <typename T>
class EffectPasses
{
public:
    EffectPasses(EffectPrograms& programs, ProgramSet set) : Programs(programs), Set(set) {}

    // the passes, whose programs are asked for on the first call; null while they're built and if that failed
    T* Get()
    {
        if (!Made)
        {
            if (const ProgramList* programs = Programs.Get(Set))
                Made = std::make_unique<T>(*programs);
        }
        return Made.get();
    }
    // the passes if they were made
    T* Value() const { return Made.get(); }

private:
    EffectPrograms& Programs;
    const ProgramSet Set;
    std::unique_ptr<T> Made;
};

// a pass that keeps its input's size, with an effect's program
class EffectPass : public PrePass
{
public:
    explicit EffectPass(const std::shared_ptr<Shader>& program) : PrePass(program, 1, false) {}
    explicit EffectPass(const ProgramList& programs) : EffectPass(programs[0]) {}
};

}
