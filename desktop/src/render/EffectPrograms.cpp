#include "render/EffectPrograms.h"

namespace Frontend
{

BuildState EffectPrograms::Ask(ProgramSet set)
{
    Slot& slot = Slots[(size_t)set];
    if (!slot.State)
    {
        slot.State = BuildState::Pending;
        slot.Running = std::make_shared<BackgroundBuild<ProgramList>>([build = Build, set] { return build(set); });
        StartBuild(slot.Running);
    }
    if (WaitsForBuilds && slot.Running)
        slot.Running->Wait();
    Update(slot);
    if (slot.State == BuildState::Pending)
        IsPending = true;
    return *slot.State;
}

bool EffectPrograms::IsReady(ProgramSet set)
{
    Slot& slot = Slots[(size_t)set];
    Update(slot);
    return slot.State == BuildState::Ready;
}

const ProgramList* EffectPrograms::Get(ProgramSet set)
{
    return Ask(set) == BuildState::Ready ? Slots[(size_t)set].Programs.get() : nullptr;
}

void EffectPrograms::Update(Slot& slot)
{
    if (!slot.Running || !slot.Running->IsFinished())
        return;
    slot.Programs = slot.Running->Take();
    slot.Running.reset();
    slot.State = slot.Programs ? BuildState::Ready : BuildState::Failed;
    Finished++;
}

void EffectPrograms::Delete()
{
    for (Slot& slot : Slots)
    {
        if (slot.Running)
            slot.Running->Drop();
        slot = {};
    }
}

}
